#include "conn.h"
#include "sem.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

namespace {

constexpr int kConnectTimeoutMs = 5000;
constexpr int kPollTimeoutMs = 1000;

struct timespec deadlineAfter(int milliseconds) {
    struct timespec value {};
    clock_gettime(CLOCK_MONOTONIC, &value);
    value.tv_sec += milliseconds / 1000;
    value.tv_nsec += (milliseconds % 1000) * 1000000L;
    if (value.tv_nsec >= 1000000000L) {
        value.tv_sec += 1;
        value.tv_nsec -= 1000000000L;
    }
    return value;
}

bool deadlineReached(const struct timespec& deadline) {
    struct timespec now {};
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec != deadline.tv_sec) {
        return now.tv_sec > deadline.tv_sec;
    }
    return now.tv_nsec >= deadline.tv_nsec;
}

bool setNonBlocking(int descriptor) {
    int flags = fcntl(descriptor, F_GETFL, 0);
    if (flags < 0) {
        return false;
    }
    return fcntl(descriptor, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool fillAddress(const std::string& path, sockaddr_un& address) {
    if (path.size() >= sizeof(address.sun_path)) {
        return false;
    }
    std::memset(&address, 0, sizeof address);
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
    return true;
}

}

struct Conn::Impl {
    std::string path;
    std::string semName;
    bool create;
    std::atomic<bool> stopped;
    int listenFd;
    int fd;
    Semaphore sem;
    std::string error;

    Impl(const std::string& id, bool owner)
        : path("/tmp/chat_" + id + ".sock"), semName("/chat_" + id + "_sem"),
          create(owner), stopped(false), listenFd(-1), fd(-1) {
        if (create) {
            unlink(path.c_str());
            listenFd = socket(AF_UNIX, SOCK_STREAM, 0);
            if (listenFd < 0) {
                error = std::string("socket: ") + std::strerror(errno);
                return;
            }

            sockaddr_un address {};
            if (!fillAddress(path, address)) {
                error = "слишком длинный путь сокета";
                close(listenFd);
                listenFd = -1;
                return;
            }
            if (bind(listenFd, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0) {
                error = std::string("bind: ") + std::strerror(errno);
                close(listenFd);
                listenFd = -1;
                return;
            }
            if (listen(listenFd, 1) != 0) {
                error = std::string("listen: ") + std::strerror(errno);
                close(listenFd);
                listenFd = -1;
                return;
            }
        }

        bool ready = create ? sem.create(semName) : sem.open(semName);
        if (!ready) {
            error = sem.error();
        }
    }

    ~Impl() {
        stop();
    }

    bool accept() {
        error.clear();
        if (stopped) {
            error = "соединение остановлено";
            return false;
        }
        if (listenFd < 0) {
            error = "сокет не создан";
            return false;
        }

        struct timespec deadline = deadlineAfter(kConnectTimeoutMs);
        while (!deadlineReached(deadline)) {
            struct pollfd descriptor {};
            descriptor.fd = listenFd;
            descriptor.events = POLLIN;
            int result = poll(&descriptor, 1, 100);
            if (result < 0) {
                if (errno == EINTR) {
                    continue;
                }
                error = std::string("poll: ") + std::strerror(errno);
                return false;
            }
            if (result == 0) {
                continue;
            }
            if (descriptor.revents & (POLLERR | POLLNVAL)) {
                error = "ошибка прослушивания сокета";
                return false;
            }

            int client = ::accept(listenFd, nullptr, nullptr);
            if (client < 0) {
                if (errno == EINTR) {
                    continue;
                }
                error = std::string("accept: ") + std::strerror(errno);
                return false;
            }
            if (!setNonBlocking(client)) {
                error = std::string("fcntl: ") + std::strerror(errno);
                close(client);
                return false;
            }
            fd = client;
            close(listenFd);
            listenFd = -1;
            return true;
        }

        error = "тайм-аут ожидания подключения";
        return false;
    }

    bool connect() {
        error.clear();
        if (stopped) {
            error = "соединение остановлено";
            return false;
        }

        int client = socket(AF_UNIX, SOCK_STREAM, 0);
        if (client < 0) {
            error = std::string("socket: ") + std::strerror(errno);
            return false;
        }
        if (!setNonBlocking(client)) {
            error = std::string("fcntl: ") + std::strerror(errno);
            close(client);
            return false;
        }

        sockaddr_un address {};
        if (!fillAddress(path, address)) {
            error = "слишком длинный путь сокета";
            close(client);
            return false;
        }

        int result = ::connect(client, reinterpret_cast<sockaddr*>(&address), sizeof address);
        if (result != 0 && errno != EINPROGRESS) {
            error = std::string("connect: ") + std::strerror(errno);
            close(client);
            return false;
        }
        if (result != 0) {
            struct pollfd descriptor {};
            descriptor.fd = client;
            descriptor.events = POLLOUT;
            int waited = poll(&descriptor, 1, kConnectTimeoutMs);
            if (waited <= 0) {
                error = "тайм-аут подключения к сокету";
                close(client);
                return false;
            }
            int socketError = 0;
            socklen_t length = sizeof socketError;
            if (getsockopt(client, SOL_SOCKET, SO_ERROR, &socketError, &length) != 0) {
                error = std::string("getsockopt: ") + std::strerror(errno);
                close(client);
                return false;
            }
            if (socketError != 0) {
                error = std::string("connect: ") + std::strerror(socketError);
                close(client);
                return false;
            }
        }

        fd = client;
        return true;
    }

    bool read(void* buffer, std::size_t count) {
        error.clear();
        if (fd < 0) {
            error = "сокет не открыт";
            return false;
        }

        char* data = static_cast<char*>(buffer);
        std::size_t done = 0;
        while (!stopped) {
            struct pollfd descriptor {};
            descriptor.fd = fd;
            descriptor.events = POLLIN;
            int result = poll(&descriptor, 1, kPollTimeoutMs);
            if (result < 0) {
                if (errno == EINTR) {
                    continue;
                }
                error = std::string("poll: ") + std::strerror(errno);
                return false;
            }
            if (result == 0) {
                continue;
            }
            if (descriptor.revents & POLLNVAL) {
                error = "сокет закрыт";
                return false;
            }

            ssize_t received = recv(fd, data + done, count - done, 0);
            if (received < 0) {
                if (errno == EINTR || errno == EAGAIN) {
                    continue;
                }
                error = std::string("recv: ") + std::strerror(errno);
                return false;
            }
            if (received == 0) {
                error = "соединение закрыто";
                return false;
            }
            done += static_cast<std::size_t>(received);
            if (done == count) {
                return true;
            }
        }

        error = "соединение остановлено";
        return false;
    }

    bool write(const void* buffer, std::size_t count) {
        error.clear();
        if (fd < 0) {
            error = "сокет не открыт";
            return false;
        }
        if (!sem.wait(5)) {
            error = sem.error();
            return false;
        }

        const char* data = static_cast<const char*>(buffer);
        std::size_t done = 0;
        bool success = true;
        while (done < count) {
            struct pollfd descriptor {};
            descriptor.fd = fd;
            descriptor.events = POLLOUT;
            int result = poll(&descriptor, 1, kConnectTimeoutMs);
            if (result < 0) {
                if (errno == EINTR) {
                    continue;
                }
                error = std::string("poll: ") + std::strerror(errno);
                success = false;
                break;
            }
            if (result == 0 || (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))) {
                error = "тайм-аут записи в сокет";
                success = false;
                break;
            }

            ssize_t sent = send(fd, data + done, count - done, MSG_NOSIGNAL);
            if (sent < 0) {
                if (errno == EINTR || errno == EAGAIN) {
                    continue;
                }
                error = std::string("send: ") + std::strerror(errno);
                success = false;
                break;
            }
            if (sent == 0) {
                error = "соединение закрыто";
                success = false;
                break;
            }
            done += static_cast<std::size_t>(sent);
        }

        if (!sem.post() && success) {
            error = sem.error();
            success = false;
        }
        return success;
    }

    void stop() {
        if (stopped.exchange(true)) {
            return;
        }
        if (listenFd >= 0) {
            close(listenFd);
            listenFd = -1;
        }
        if (fd >= 0) {
            close(fd);
            fd = -1;
        }
        sem.close();
        if (create) {
            unlink(path.c_str());
        }
    }
};

Conn::Conn(const std::string& id, bool create) : impl_(new Impl(id, create)) {
}

Conn::~Conn() {
    delete impl_;
}

bool Conn::accept() {
    return impl_->accept();
}

bool Conn::connect() {
    return impl_->connect();
}

bool Conn::read(void* buffer, std::size_t count) {
    return impl_->read(buffer, count);
}

bool Conn::write(const void* buffer, std::size_t count) {
    return impl_->write(buffer, count);
}

void Conn::stop() {
    impl_->stop();
}

const std::string& Conn::error() const {
    return impl_->error;
}
