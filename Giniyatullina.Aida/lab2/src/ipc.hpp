#pragma once

#include <semaphore.h>
#include <signal.h>
#include <sys/types.h>

#include <chrono>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>

namespace lab2 {

using Clock = std::chrono::steady_clock;
using Deadline = Clock::time_point;

inline constexpr auto kIpcTimeout = std::chrono::seconds(5);

class IpcError : public std::runtime_error {
 public:
    using std::runtime_error::runtime_error;
};

class TimeoutError : public IpcError {
 public:
    explicit TimeoutError(const std::string& operation)
        : IpcError(operation + ": превышен тайм-аут 5 секунд") {}
};

[[noreturn]] void fail(const std::string& operation);
[[noreturn]] void fail(const std::string& operation, int error);

class Fd {
 public:
    Fd() = default;
    explicit Fd(int value);
    ~Fd();

    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& other) noexcept;
    Fd& operator=(Fd&& other) noexcept;

    int get() const { return value_; }

 private:
    int value_ = -1;
};

struct Session {
    pid_t host = 0;
    int id = 0;

    std::string directory() const;
    std::string path(const std::string& suffix) const;
    std::string semaphore(const std::string& suffix) const;
};

class OwnedPath {
 public:
    OwnedPath(std::string name, bool directory);
    ~OwnedPath();

    OwnedPath(const OwnedPath&) = delete;
    OwnedPath& operator=(const OwnedPath&) = delete;

    const std::string& name() const { return name_; }
    void takeOwnership() { owned_ = true; }

 private:
    std::string name_;
    bool directory_;
    bool owned_ = false;
};

class NamedSemaphore {
 public:
    NamedSemaphore(std::string name, bool create);
    ~NamedSemaphore();

    NamedSemaphore(const NamedSemaphore&) = delete;
    NamedSemaphore& operator=(const NamedSemaphore&) = delete;

    void wait(Deadline deadline);
    void post();
    void unlinkName();

 private:
    std::string name_;
    bool owned_ = false;
    sem_t* semaphore_ = SEM_FAILED;
};

void waitFd(int descriptor, short events, Deadline deadline, const char* operation);
void readAll(int descriptor, void* buffer, std::size_t count, Deadline deadline);
void writeAll(int descriptor, const void* buffer, std::size_t count, Deadline deadline);

Fd listenUnix(OwnedPath& path, int type);
Fd acceptUnix(int listener, pid_t peer, Deadline deadline);
Fd connectUnix(const OwnedPath& path, int type, pid_t peer, Deadline deadline);

sigset_t blockSignals(bool host);
void sendHandshake(pid_t recipient, int value);
int awaitHandshake(const sigset_t& signalMask, pid_t host);

const char* transportName();
int transportCode();

}  // namespace lab2