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
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace {

constexpr int kOpenTimeoutMs = 5000;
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

int openWritable(const std::string& path, std::string& error) {
    struct timespec deadline = deadlineAfter(kOpenTimeoutMs);
    while (true) {
        int descriptor = open(path.c_str(), O_WRONLY | O_NONBLOCK);
        if (descriptor >= 0) {
            return descriptor;
        }
        if (errno != ENXIO && errno != EINTR) {
            error = "open " + path + ": " + std::strerror(errno);
            return -1;
        }
        if (deadlineReached(deadline)) {
            error = "тайм-аут открытия именованного канала";
            return -1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

}

struct Conn::Impl {
    std::string inPath;
    std::string outPath;
    std::string semName;
    bool create;
    std::atomic<bool> stopped;
    int inFd;
    int outFd;
    Semaphore sem;
    std::string error;

    Impl(const std::string& id, bool owner)
        : inPath("/tmp/chat_" + id + "_c2s"), outPath("/tmp/chat_" + id + "_s2c"),
          semName("/chat_" + id + "_sem"), create(owner), stopped(false), inFd(-1),
          outFd(-1) {
        if (create) {
            unlink(inPath.c_str());
            unlink(outPath.c_str());
            if (mkfifo(inPath.c_str(), 0600) != 0) {
                error = "mkfifo " + inPath + ": " + std::strerror(errno);
                return;
            }
            if (mkfifo(outPath.c_str(), 0600) != 0) {
                error = "mkfifo " + outPath + ": " + std::strerror(errno);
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

        inFd = open(inPath.c_str(), O_RDONLY | O_NONBLOCK);
        if (inFd < 0) {
            error = "open " + inPath + ": " + std::strerror(errno);
            return false;
        }

        outFd = openWritable(outPath, error);
        if (outFd < 0) {
            close(inFd);
            inFd = -1;
            return false;
        }

        char ready = 'R';
        ssize_t sent = ::write(outFd, &ready, 1);
        if (sent != 1) {
            error = std::string("write: ") + std::strerror(errno);
            close(inFd);
            close(outFd);
            inFd = -1;
            outFd = -1;
            return false;
        }
        return true;
    }

    bool connect() {
        error.clear();
        if (stopped) {
            error = "соединение остановлено";
            return false;
        }

        outFd = openWritable(inPath, error);
        if (outFd < 0) {
            return false;
        }

        inFd = open(outPath.c_str(), O_RDONLY | O_NONBLOCK);
        if (inFd < 0) {
            error = "open " + outPath + ": " + std::strerror(errno);
            close(outFd);
            outFd = -1;
            return false;
        }

        struct timespec deadline = deadlineAfter(kOpenTimeoutMs);
        while (!deadlineReached(deadline)) {
            struct pollfd descriptor {};
            descriptor.fd = inFd;
            descriptor.events = POLLIN;
            int result = poll(&descriptor, 1, 100);
            if (result < 0) {
                if (errno == EINTR) {
                    continue;
                }
                error = std::string("poll: ") + std::strerror(errno);
                close(inFd);
                close(outFd);
                inFd = -1;
                outFd = -1;
                return false;
            }
            if (result == 0) {
                continue;
            }

            char ready = 0;
            ssize_t received = ::read(inFd, &ready, 1);
            if (received < 0) {
                if (errno == EINTR || errno == EAGAIN) {
                    continue;
                }
                error = std::string("read: ") + std::strerror(errno);
                close(inFd);
                close(outFd);
                inFd = -1;
                outFd = -1;
                return false;
            }
            if (received == 0) {
                error = "именованный канал закрыт";
                close(inFd);
                close(outFd);
                inFd = -1;
                outFd = -1;
                return false;
            }
            if (ready != 'R') {
                error = "неверное подтверждение соединения";
                close(inFd);
                close(outFd);
                inFd = -1;
                outFd = -1;
                return false;
            }
            return true;
        }

        error = "тайм-аут подтверждения соединения";
        close(inFd);
        close(outFd);
        inFd = -1;
        outFd = -1;
        return false;
    }

    bool read(void* buffer, std::size_t count) {
        error.clear();
        if (inFd < 0) {
            error = "именованный канал не открыт";
            return false;
        }

        char* data = static_cast<char*>(buffer);
        std::size_t done = 0;
        while (!stopped) {
            struct pollfd descriptor {};
            descriptor.fd = inFd;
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
                error = "именованный канал закрыт";
                return false;
            }

            ssize_t received = ::read(inFd, data + done, count - done);
            if (received < 0) {
                if (errno == EINTR || errno == EAGAIN) {
                    continue;
                }
                error = std::string("read: ") + std::strerror(errno);
                return false;
            }
            if (received == 0) {
                error = "именованный канал закрыт";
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
        if (outFd < 0) {
            error = "именованный канал не открыт";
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
            descriptor.fd = outFd;
            descriptor.events = POLLOUT;
            int result = poll(&descriptor, 1, kOpenTimeoutMs);
            if (result < 0) {
                if (errno == EINTR) {
                    continue;
                }
                error = std::string("poll: ") + std::strerror(errno);
                success = false;
                break;
            }
            if (result == 0 || (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))) {
                error = "тайм-аут записи в именованный канал";
                success = false;
                break;
            }

            ssize_t sent = ::write(outFd, data + done, count - done);
            if (sent < 0) {
                if (errno == EINTR || errno == EAGAIN) {
                    continue;
                }
                error = std::string("write: ") + std::strerror(errno);
                success = false;
                break;
            }
            if (sent == 0) {
                error = "именованный канал закрыт";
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
        if (inFd >= 0) {
            close(inFd);
            inFd = -1;
        }
        if (outFd >= 0) {
            close(outFd);
            outFd = -1;
        }
        sem.close();
        if (create) {
            unlink(inPath.c_str());
            unlink(outPath.c_str());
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
