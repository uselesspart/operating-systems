#include <fcntl.h>
#include <poll.h>
#include <semaphore.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <string>

#include "conn.h"
#include "log.h"

namespace {

constexpr int kSlots = 8;
constexpr long kSliceMs = 100;

struct SyncBlock {
    sem_t items[2];
    sem_t slots[2];
};

int g_pipe[2][2] = {{-1, -1}, {-1, -1}};
SyncBlock* g_sync = nullptr;

double monotonicSec() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

enum class SemResult { Ok, Timeout, Error };

SemResult semWaitSlice(sem_t* s, long sliceMs) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += sliceMs / 1000;
    ts.tv_nsec += (sliceMs % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    while (sem_timedwait(s, &ts) != 0) {
        if (errno == EINTR) continue;
        return errno == ETIMEDOUT ? SemResult::Timeout : SemResult::Error;
    }
    return SemResult::Ok;
}

bool acquire(sem_t* s, int fd, bool forRead, const char* what) {
    const double deadline = monotonicSec() + kConnTimeoutSec;
    while (true) {
        const SemResult r = semWaitSlice(s, kSliceMs);
        if (r == SemResult::Ok) return true;
        if (r == SemResult::Error) {
            logError(std::string("sem_timedwait failed: ") + std::strerror(errno));
            return false;
        }
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = forRead ? POLLIN : POLLOUT;
        pfd.revents = 0;
        if (poll(&pfd, 1, 0) > 0) {
            const bool closed = forRead ? ((pfd.revents & POLLHUP) && !(pfd.revents & POLLIN))
                                        : ((pfd.revents & (POLLERR | POLLHUP)) != 0);
            if (closed) {
                logError(std::string("pipe closed by the other side while waiting for ") + what);
                return false;
            }
        }
        if (monotonicSec() >= deadline) {
            logError(std::string("timeout (") + std::to_string(kConnTimeoutSec) + " s) waiting for " + what);
            return false;
        }
    }
}

bool waitFd(int fd, short events, double deadline, const char* what) {
    while (true) {
        const double left = deadline - monotonicSec();
        if (left <= 0) {
            logError(std::string("timeout (") + std::to_string(kConnTimeoutSec) + " s) in " + what);
            return false;
        }
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = events;
        pfd.revents = 0;
        const int r = poll(&pfd, 1, static_cast<int>(left * 1000.0) + 1);
        if (r > 0) return true;
        if (r < 0 && errno != EINTR) {
            logError(std::string("poll failed: ") + std::strerror(errno));
            return false;
        }
    }
}

bool readExact(int fd, void* buf, size_t n, double deadline) {
    size_t got = 0;
    while (got < n) {
        const ssize_t k = read(fd, static_cast<char*>(buf) + got, n - got);
        if (k > 0) {
            got += static_cast<size_t>(k);
        } else if (k == 0) {
            logError("pipe closed by the other side");
            return false;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (!waitFd(fd, POLLIN, deadline, "pipe read")) return false;
        } else if (errno != EINTR) {
            logError(std::string("read failed: ") + std::strerror(errno));
            return false;
        }
    }
    return true;
}

bool writeAll(int fd, const void* buf, size_t n, double deadline) {
    size_t sent = 0;
    while (sent < n) {
        const ssize_t k = write(fd, static_cast<const char*>(buf) + sent, n - sent);
        if (k >= 0) {
            sent += static_cast<size_t>(k);
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (!waitFd(fd, POLLOUT, deadline, "pipe write (pipe is full)")) return false;
        } else if (errno != EINTR) {
            logError(std::string("write failed: ") + std::strerror(errno));
            return false;
        }
    }
    return true;
}

void setNonBlocking(int fd) {
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

}

struct Conn::Impl {
    int rfd = -1;
    int wfd = -1;
    int rdir = 0;
    int wdir = 0;
    bool host = false;
    SyncBlock* sync = nullptr;
};

const char* Conn::TypeName() { return "pipe"; }

bool Conn::Prepare(int) {
    if (pipe(g_pipe[0]) != 0 || pipe(g_pipe[1]) != 0) {
        logError(std::string("pipe failed: ") + std::strerror(errno));
        return false;
    }
    void* p = mmap(nullptr, sizeof(SyncBlock), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        logError(std::string("mmap failed: ") + std::strerror(errno));
        return false;
    }
    g_sync = static_cast<SyncBlock*>(p);
    for (int d = 0; d < 2; ++d) {
        if (sem_init(&g_sync->items[d], 1, 0) != 0 || sem_init(&g_sync->slots[d], 1, kSlots) != 0) {
            logError(std::string("sem_init failed: ") + std::strerror(errno));
            return false;
        }
    }
    return true;
}

Conn::Conn(int, bool create) : impl_(new Impl) {
    signal(SIGPIPE, SIG_IGN);
    if (g_pipe[0][0] < 0 || !g_sync) {
        logError("pipe: Conn::Prepare was not called before fork");
        return;
    }
    impl_->host = create;
    impl_->sync = g_sync;
    if (create) {
        close(g_pipe[0][0]);
        close(g_pipe[1][1]);
        impl_->wfd = g_pipe[0][1];
        impl_->rfd = g_pipe[1][0];
        impl_->wdir = 0;
        impl_->rdir = 1;
    } else {
        close(g_pipe[0][1]);
        close(g_pipe[1][0]);
        impl_->rfd = g_pipe[0][0];
        impl_->wfd = g_pipe[1][1];
        impl_->rdir = 0;
        impl_->wdir = 1;
    }
    setNonBlocking(impl_->rfd);
    setNonBlocking(impl_->wfd);
    g_pipe[0][0] = g_pipe[0][1] = g_pipe[1][0] = g_pipe[1][1] = -1;
    g_sync = nullptr;
}

Conn::~Conn() {
    if (impl_->rfd >= 0) close(impl_->rfd);
    if (impl_->wfd >= 0) close(impl_->wfd);
    if (impl_->sync) {
        if (impl_->host) {
            for (int d = 0; d < 2; ++d) {
                sem_destroy(&impl_->sync->items[d]);
                sem_destroy(&impl_->sync->slots[d]);
            }
        }
        munmap(impl_->sync, sizeof(SyncBlock));
    }
    delete impl_;
}

bool Conn::ok() const { return impl_->rfd >= 0 && impl_->wfd >= 0 && impl_->sync != nullptr; }

bool Conn::Write(const void* buf, size_t count) {
    if (!ok() || count == 0 || count > kMaxMsg) return false;
    SyncBlock* sb = impl_->sync;

    if (!acquire(&sb->slots[impl_->wdir], impl_->wfd, false, "free slot in the channel (write)")) return false;

    unsigned char frame[sizeof(uint32_t) + kMaxMsg];
    const uint32_t len = static_cast<uint32_t>(count);
    std::memcpy(frame, &len, sizeof(len));
    std::memcpy(frame + sizeof(len), buf, count);
    if (!writeAll(impl_->wfd, frame, sizeof(len) + count, monotonicSec() + kConnTimeoutSec)) return false;

    sem_post(&sb->items[impl_->wdir]);
    return true;
}

bool Conn::Read(void* buf, size_t count) {
    if (!ok() || count == 0 || count > kMaxMsg) return false;
    SyncBlock* sb = impl_->sync;

    if (!acquire(&sb->items[impl_->rdir], impl_->rfd, true, "message (read)")) return false;

    const double deadline = monotonicSec() + kConnTimeoutSec;
    uint32_t len = 0;
    if (!readExact(impl_->rfd, &len, sizeof(len), deadline)) return false;
    if (len != count) {
        logError("unexpected message size");
        return false;
    }
    if (!readExact(impl_->rfd, buf, count, deadline)) return false;

    sem_post(&sb->slots[impl_->rdir]);
    return true;
}
