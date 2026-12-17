#include "ipc.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <system_error>
#include <thread>
#include <utility>

namespace lab2 {
namespace {

sockaddr_un makeAddress(const OwnedPath& path) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.name().size() >= sizeof(address.sun_path)) {
        fail("путь Unix-сокета", ENAMETOOLONG);
    }
    std::memcpy(address.sun_path, path.name().c_str(), path.name().size() + 1);
    return address;
}

bool isExpectedPeer(int socket, pid_t peer) {
    ucred credentials{};
    socklen_t size = sizeof(credentials);
    if (getsockopt(socket, SOL_SOCKET, SO_PEERCRED, &credentials, &size) < 0) {
        fail("получение SO_PEERCRED");
    }
    return credentials.pid == peer && credentials.uid == getuid();
}

}  // namespace

void fail(const std::string& operation, int error) {
    throw std::system_error(error, std::generic_category(), operation);
}

void fail(const std::string& operation) {
    fail(operation, errno);
}

Fd::Fd(int value) : value_(value) {
    if (value_ < 0) {
        fail("получение файлового дескриптора");
    }
}

Fd::~Fd() {
    if (value_ >= 0) {
        close(value_);
    }
}

Fd::Fd(Fd&& other) noexcept : value_(std::exchange(other.value_, -1)) {}

Fd& Fd::operator=(Fd&& other) noexcept {
    if (this != &other) {
        if (value_ >= 0) {
            close(value_);
        }
        value_ = std::exchange(other.value_, -1);
    }
    return *this;
}

std::string Session::directory() const {
    return "/tmp/lab2-" + std::to_string(static_cast<long>(getuid())) + "-" +
           std::to_string(static_cast<long>(host));
}

std::string Session::path(const std::string& suffix) const {
    return directory() + "/" + std::to_string(id) + "-" + suffix;
}

std::string Session::semaphore(const std::string& suffix) const {
    return "/lab2-" + std::to_string(static_cast<long>(getuid())) + "-" +
           std::to_string(static_cast<long>(host)) + "-" + std::to_string(id) + "-" +
           suffix;
}

OwnedPath::OwnedPath(std::string name, bool directory)
    : name_(std::move(name)), directory_(directory) {}

OwnedPath::~OwnedPath() {
    if (!owned_) {
        return;
    }
    if (directory_) {
        rmdir(name_.c_str());
    } else {
        unlink(name_.c_str());
    }
}

NamedSemaphore::NamedSemaphore(std::string name, bool create)
    : name_(std::move(name)), owned_(create) {
    if (create) {
        semaphore_ = sem_open(name_.c_str(), O_CREAT | O_EXCL, 0600, 0);
        if (semaphore_ == SEM_FAILED && errno == EEXIST) {
            sem_unlink(name_.c_str());
            semaphore_ = sem_open(name_.c_str(), O_CREAT | O_EXCL, 0600, 0);
        }
    } else {
        const Deadline deadline = Clock::now() + kIpcTimeout;
        while (true) {
            semaphore_ = sem_open(name_.c_str(), 0);
            if (semaphore_ != SEM_FAILED || errno != ENOENT || Clock::now() >= deadline) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    if (semaphore_ == SEM_FAILED) {
        fail("sem_open " + name_);
    }
}

NamedSemaphore::~NamedSemaphore() {
    if (owned_) {
        sem_unlink(name_.c_str());
    }
    if (semaphore_ != SEM_FAILED) {
        sem_close(semaphore_);
    }
}

void NamedSemaphore::wait(Deadline deadline) {
    const Clock::time_point now = Clock::now();
    if (now >= deadline) {
        throw TimeoutError("ожидание семафора");
    }

    const auto remaining =
        std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now);
    timespec limit{};
    if (clock_gettime(CLOCK_REALTIME, &limit) < 0) {
        fail("clock_gettime");
    }
    limit.tv_sec += static_cast<time_t>(remaining.count() / 1000000000);
    limit.tv_nsec += static_cast<long>(remaining.count() % 1000000000);
    limit.tv_sec += limit.tv_nsec / 1000000000;
    limit.tv_nsec %= 1000000000;

    while (sem_timedwait(semaphore_, &limit) < 0) {
        if (errno == ETIMEDOUT) {
            throw TimeoutError("ожидание семафора");
        }
        if (errno != EINTR) {
            fail("sem_timedwait");
        }
    }
}

void NamedSemaphore::post() {
    if (sem_post(semaphore_) < 0) {
        fail("sem_post");
    }
}

void NamedSemaphore::unlinkName() {
    if (owned_) {
        if (sem_unlink(name_.c_str()) < 0 && errno != ENOENT) {
            fail("sem_unlink " + name_);
        }
        owned_ = false;
    }
}

void waitFd(int descriptor, short events, Deadline deadline, const char* operation) {
    pollfd entry{descriptor, events, 0};
    while (true) {
        const Clock::time_point now = Clock::now();
        if (now >= deadline) {
            throw TimeoutError(operation);
        }
        const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - now);
        const int ready = poll(&entry, 1, std::max(0, static_cast<int>(milliseconds.count())));
        if (ready > 0) {
            if ((entry.revents & POLLNVAL) != 0) {
                fail(operation, EBADF);
            }
            return;
        }
        if (ready < 0 && errno != EINTR) {
            fail(operation);
        }
    }
}

void readAll(int descriptor, void* buffer, std::size_t count, Deadline deadline) {
    auto* bytes = static_cast<char*>(buffer);
    while (count > 0) {
        waitFd(descriptor, POLLIN, deadline, "чтение");
        const ssize_t amount = read(descriptor, bytes, count);
        if (amount == 0) {
            throw IpcError("канал закрыт другой стороной");
        }
        if (amount < 0) {
            if (errno == EINTR || errno == EAGAIN) {
                continue;
            }
            fail("чтение");
        }
        bytes += amount;
        count -= static_cast<std::size_t>(amount);
    }
}

void writeAll(int descriptor, const void* buffer, std::size_t count, Deadline deadline) {
    auto* bytes = static_cast<const char*>(buffer);
    while (count > 0) {
        waitFd(descriptor, POLLOUT, deadline, "запись");
        const ssize_t amount = write(descriptor, bytes, count);
        if (amount <= 0) {
            if (amount < 0 && (errno == EINTR || errno == EAGAIN)) {
                continue;
            }
            fail("запись");
        }
        bytes += amount;
        count -= static_cast<std::size_t>(amount);
    }
}

Fd listenUnix(OwnedPath& path, int type) {
    Fd listener(socket(AF_UNIX, type | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    const sockaddr_un address = makeAddress(path);
    if (bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) <
        0) {
        fail("bind " + path.name());
    }
    path.takeOwnership();
    if (listen(listener.get(), 16) < 0) {
        fail("listen");
    }
    return listener;
}

Fd acceptUnix(int listener, pid_t peer, Deadline deadline) {
    while (true) {
        waitFd(listener, POLLIN, deadline, "accept");
        const int connection =
            accept4(listener, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (connection < 0) {
            if (errno == EINTR || errno == EAGAIN) {
                continue;
            }
            fail("accept");
        }
        Fd result(connection);
        if (isExpectedPeer(result.get(), peer)) {
            return result;
        }
    }
}

Fd connectUnix(const OwnedPath& path, int type, pid_t peer, Deadline deadline) {
    const sockaddr_un address = makeAddress(path);
    while (true) {
        Fd connection(socket(AF_UNIX, type | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
        if (connect(connection.get(), reinterpret_cast<const sockaddr*>(&address),
                    sizeof(address)) < 0) {
            if (errno == ENOENT) {
                if (Clock::now() >= deadline) {
                    throw TimeoutError("ожидание сокета " + path.name());
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                continue;
            }
            if (errno != EINPROGRESS) {
                fail("connect " + path.name());
            }
            waitFd(connection.get(), POLLOUT, deadline, "connect");
            int error = 0;
            socklen_t size = sizeof(error);
            if (getsockopt(connection.get(), SOL_SOCKET, SO_ERROR, &error, &size) < 0) {
                fail("получение SO_ERROR");
            }
            if (error != 0) {
                fail("connect " + path.name(), error);
            }
        }
        if (!isExpectedPeer(connection.get(), peer)) {
            throw IpcError("сокет принадлежит другому процессу");
        }
        return connection;
    }
}

sigset_t blockSignals(bool host) {
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGUSR1);
    if (host) {
        sigaddset(&signals, SIGINT);
        sigaddset(&signals, SIGTERM);
    }
    const int error = pthread_sigmask(SIG_BLOCK, &signals, nullptr);
    if (error != 0) {
        fail("pthread_sigmask", error);
    }

    struct sigaction ignore {};
    sigemptyset(&ignore.sa_mask);
    ignore.sa_handler = SIG_IGN;
    if (sigaction(SIGPIPE, &ignore, nullptr) < 0) {
        fail("sigaction SIGPIPE");
    }
    return signals;
}

void sendHandshake(pid_t recipient, int value) {
    union sigval payload {};
    payload.sival_int = value;
    if (sigqueue(recipient, SIGUSR1, payload) < 0) {
        fail("отправка SIGUSR1");
    }
}

int awaitHandshake(const sigset_t& signalMask, pid_t host) {
    const Deadline deadline = Clock::now() + kIpcTimeout;
    Clock::time_point nextRequest = Clock::now();

    while (Clock::now() < deadline) {
        const Clock::time_point now = Clock::now();
        if (now >= nextRequest) {
            sendHandshake(host, transportCode());
            nextRequest = now + std::chrono::milliseconds(200);
        }

        const Clock::time_point until = std::min(deadline, nextRequest);
        const auto wait = std::chrono::duration_cast<std::chrono::nanoseconds>(until - now);
        timespec timeout{};
        timeout.tv_sec = static_cast<time_t>(wait.count() / 1000000000);
        timeout.tv_nsec = static_cast<long>(wait.count() % 1000000000);

        siginfo_t info{};
        const int result = sigtimedwait(&signalMask, &info, &timeout);
        if (result < 0) {
            if (errno == EINTR || errno == EAGAIN) {
                continue;
            }
            fail("ожидание SIGUSR1");
        }
        if (info.si_pid == host && info.si_uid == getuid() &&
            info.si_code == SI_QUEUE) {
            if (info.si_value.sival_int <= 0) {
                throw IpcError("хост отклонил подключение: проверьте тип транспорта");
            }
            return info.si_value.sival_int;
        }
    }
    throw TimeoutError("ожидание ответа хоста по SIGUSR1");
}

int transportCode() {
    int code = 7;
    for (const char* character = transportName(); *character != '\0'; ++character) {
        code = (code * 31 + static_cast<unsigned char>(*character)) % 65521;
    }
    return code == 0 ? 1 : code;
}

}  // namespace lab2