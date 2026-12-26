#!/usr/bin/env bash
set -euo pipefail

mkdir -p include src

cat > include/ipc_link.h <<'EOF'
#pragma once
#include <memory>
#include <string>

class ProcessSync;

enum class WriteStatus { Ok, Busy, Closed, Error };
enum class ReadStatus  { Line, Nothing, Closed, Error };

class IpcLink {
public:
    virtual ~IpcLink() = default;

    virtual bool connect(ProcessSync& sync, char role, int timeoutMs) = 0;
    virtual void close() = 0;

    virtual WriteStatus writeLine(const std::string& line) = 0;
    virtual ReadStatus  readLine(std::string& out) = 0;

    virtual int pollFd() const = 0;
    virtual std::string lastError() const = 0;
};

std::unique_ptr<IpcLink> makeLink();
EOF

cat > include/process_sync.h <<'EOF'
#pragma once
#include <semaphore.h>
#include <string>
#include <sys/types.h>

constexpr unsigned kSyncSlots = 8;
constexpr int kSyncTimeoutMs = 5000;

struct SharedSemaphores {
    sem_t resource_ready;
    sem_t client_ready;
    sem_t host_slots;
    sem_t client_slots;
};

class ProcessSync {
public:
    ProcessSync();
    ~ProcessSync();
    ProcessSync(const ProcessSync&) = delete;
    ProcessSync& operator=(const ProcessSync&) = delete;

    bool ok() const { return m_shared != nullptr && m_error.empty(); }
    const std::string& initError() const { return m_error; }

    static bool wait(sem_t* sem, int timeoutMs);
    static void post(sem_t* sem);

    bool waitResourceReady(int timeoutMs);
    void postResourceReady();

    bool waitClientReady(int timeoutMs);
    void postClientReady();

    bool acquireSlot(char sender, int timeoutMs);
    void releaseSlot(char sender);

private:
    SharedSemaphores* m_shared = nullptr;
    std::string m_error;
    pid_t m_ownerPid = 0;
};
EOF

cat > src/process_sync.cpp <<'EOF'
#include "process_sync.h"

#include <cerrno>
#include <cstring>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

ProcessSync::ProcessSync() : m_ownerPid(getpid()) {
    void* mem = mmap(nullptr, sizeof(SharedSemaphores),
                     PROT_READ | PROT_WRITE,
                     MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) {
        m_error = std::string("mmap: ") + strerror(errno);
        return;
    }
    m_shared = static_cast<SharedSemaphores*>(mem);

    bool ok = true;
    ok = ok && (sem_init(&m_shared->resource_ready, 1, 0) == 0);
    ok = ok && (sem_init(&m_shared->client_ready, 1, 0) == 0);
    ok = ok && (sem_init(&m_shared->host_slots, 1, kSyncSlots) == 0);
    ok = ok && (sem_init(&m_shared->client_slots, 1, kSyncSlots) == 0);

    if (!ok) {
        m_error = std::string("sem_init: ") + strerror(errno);
        munmap(m_shared, sizeof(SharedSemaphores));
        m_shared = nullptr;
    }
}

ProcessSync::~ProcessSync() {
    if (!m_shared) return;
    if (getpid() == m_ownerPid) {
        sem_destroy(&m_shared->resource_ready);
        sem_destroy(&m_shared->client_ready);
        sem_destroy(&m_shared->host_slots);
        sem_destroy(&m_shared->client_slots);
    }
    munmap(m_shared, sizeof(SharedSemaphores));
    m_shared = nullptr;
}

bool ProcessSync::wait(sem_t* sem, int timeoutMs) {
    timespec ts{};
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += timeoutMs / 1000;
    ts.tv_nsec += (timeoutMs % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    for (;;) {
        if (sem_timedwait(sem, &ts) == 0) return true;
        if (errno == EINTR) continue;
        return false;
    }
}

void ProcessSync::post(sem_t* sem) {
    sem_post(sem);
}

bool ProcessSync::waitResourceReady(int timeoutMs) {
    return m_shared && wait(&m_shared->resource_ready, timeoutMs);
}

void ProcessSync::postResourceReady() {
    if (m_shared) post(&m_shared->resource_ready);
}

bool ProcessSync::waitClientReady(int timeoutMs) {
    return m_shared && wait(&m_shared->client_ready, timeoutMs);
}

void ProcessSync::postClientReady() {
    if (m_shared) post(&m_shared->client_ready);
}

bool ProcessSync::acquireSlot(char sender, int timeoutMs) {
    if (!m_shared) return false;
    sem_t* s = (sender == 'H') ? &m_shared->host_slots : &m_shared->client_slots;
    return wait(s, timeoutMs);
}

void ProcessSync::releaseSlot(char sender) {
    if (!m_shared) return;
    sem_t* s = (sender == 'H') ? &m_shared->host_slots : &m_shared->client_slots;
    post(s);
}
EOF

cat > include/sync_ipc_link.h <<'EOF'
#pragma once
#include "ipc_link.h"
#include "process_sync.h"

class SyncIpcLink : public IpcLink {
public:
    ~SyncIpcLink() override = default;

    bool connect(ProcessSync& sync, char role, int timeoutMs) override;
    WriteStatus writeLine(const std::string& line) override;
    ReadStatus readLine(std::string& out) override;

    std::string lastError() const override { return m_error; }

protected:
    virtual bool doCreateHost(int timeoutMs) = 0;
    virtual bool doOpenClient(int timeoutMs) = 0;
    virtual bool doFinishHost(int timeoutMs) { (void)timeoutMs; return true; }
    virtual WriteStatus doWrite(const std::string& line) = 0;
    virtual ReadStatus doRead(std::string& out) = 0;

    void setError(const std::string& e) { m_error = e; }
    char roleChar() const { return m_role; }

private:
    ProcessSync* m_sync = nullptr;
    char m_role = 0;
    std::string m_error;
};
EOF

cat > src/sync_ipc_link.cpp <<'EOF'
#include "sync_ipc_link.h"

bool SyncIpcLink::connect(ProcessSync& sync, char role, int timeoutMs) {
    m_sync = &sync;
    m_role = role;
    if (!m_sync->ok()) {
        setError("sync is not initialized");
        return false;
    }

    if (role == 'H') {
        if (!doCreateHost(timeoutMs)) return false;
        m_sync->postResourceReady();

        if (!m_sync->waitClientReady(timeoutMs)) {
            setError("client_ready semaphore timeout");
            return false;
        }
        if (!doFinishHost(timeoutMs)) return false;
        return true;
    }

    if (!m_sync->waitResourceReady(timeoutMs)) {
        setError("resource_ready semaphore timeout");
        return false;
    }
    if (!doOpenClient(timeoutMs)) return false;
    m_sync->postClientReady();
    return true;
}

WriteStatus SyncIpcLink::writeLine(const std::string& line) {
    if (!m_sync) return WriteStatus::Error;

    if (!m_sync->acquireSlot(m_role, kSyncTimeoutMs)) {
        setError("send slot semaphore timeout");
        return WriteStatus::Busy;
    }

    WriteStatus st = doWrite(line);
    if (st != WriteStatus::Ok) {
        m_sync->releaseSlot(m_role);
        return st;
    }
    return WriteStatus::Ok;
}

ReadStatus SyncIpcLink::readLine(std::string& out) {
    ReadStatus st = doRead(out);
    if (st == ReadStatus::Line && m_sync) {
        const char peer = (m_role == 'H') ? 'C' : 'H';
        m_sync->releaseSlot(peer);
    }
    return st;
}
EOF

cat > src/conn_mq.cpp <<'EOF'
#include "sync_ipc_link.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <mqueue.h>
#include <string>
#include <unistd.h>

namespace {

constexpr size_t kMsgSize = 4096;
constexpr long kMaxMsgs = 10;

class MqLink : public SyncIpcLink {
public:
    ~MqLink() override { close(); }

    void close() override {
        if (m_rx != (mqd_t)-1) { mq_close(m_rx); m_rx = (mqd_t)-1; }
        if (m_tx != (mqd_t)-1) { mq_close(m_tx); m_tx = (mqd_t)-1; }
        if (roleChar() == 'H') {
            if (!m_nameUp.empty())   mq_unlink(m_nameUp.c_str());
            if (!m_nameDown.empty()) mq_unlink(m_nameDown.c_str());
        }
    }

    int pollFd() const override {
        return m_rx != (mqd_t)-1 ? static_cast<int>(m_rx) : -1;
    }

protected:
    bool doCreateHost(int timeoutMs) override {
        (void)timeoutMs;
        m_nameUp   = "/lab2_chat_up_"   + std::to_string(getpid());
        m_nameDown = "/lab2_chat_down_" + std::to_string(getpid());

        mq_unlink(m_nameUp.c_str());
        mq_unlink(m_nameDown.c_str());

        mq_attr attr{};
        attr.mq_maxmsg  = kMaxMsgs;
        attr.mq_msgsize = static_cast<long>(kMsgSize);

        m_rx = mq_open(m_nameUp.c_str(), O_RDONLY | O_CREAT | O_NONBLOCK, 0600, &attr);
        if (m_rx == (mqd_t)-1) {
            setError(std::string("mq_open up: ") + strerror(errno));
            return false;
        }
        m_tx = mq_open(m_nameDown.c_str(), O_WRONLY | O_CREAT | O_NONBLOCK, 0600, &attr);
        if (m_tx == (mqd_t)-1) {
            setError(std::string("mq_open down: ") + strerror(errno));
            return false;
        }
        return true;
    }

    bool doOpenClient(int timeoutMs) override {
        (void)timeoutMs;
        m_nameUp   = "/lab2_chat_up_"   + std::to_string(getppid());
        m_nameDown = "/lab2_chat_down_" + std::to_string(getppid());

        m_rx = mq_open(m_nameDown.c_str(), O_RDONLY | O_NONBLOCK);
        if (m_rx == (mqd_t)-1) {
            setError(std::string("mq_open rx: ") + strerror(errno));
            return false;
        }
        m_tx = mq_open(m_nameUp.c_str(), O_WRONLY | O_NONBLOCK);
        if (m_tx == (mqd_t)-1) {
            setError(std::string("mq_open tx: ") + strerror(errno));
            return false;
        }
        return true;
    }

    WriteStatus doWrite(const std::string& line) override {
        if (m_tx == (mqd_t)-1) return WriteStatus::Closed;
        if (line.size() >= kMsgSize) {
            setError("message too long");
            return WriteStatus::Error;
        }
        if (mq_send(m_tx, line.c_str(), line.size(), 0) == 0) return WriteStatus::Ok;
        if (errno == EAGAIN) return WriteStatus::Busy;
        setError(std::string("mq_send: ") + strerror(errno));
        return WriteStatus::Error;
    }

    ReadStatus doRead(std::string& out) override {
        if (m_rx == (mqd_t)-1) return ReadStatus::Closed;
        char buf[kMsgSize];
        ssize_t n = mq_receive(m_rx, buf, sizeof buf, nullptr);
        if (n < 0) {
            if (errno == EAGAIN) return ReadStatus::Nothing;
            setError(std::string("mq_receive: ") + strerror(errno));
            return ReadStatus::Error;
        }
        out.assign(buf, static_cast<size_t>(n));
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
        return ReadStatus::Line;
    }

private:
    mqd_t m_rx = (mqd_t)-1;
    mqd_t m_tx = (mqd_t)-1;
    std::string m_nameUp;
    std::string m_nameDown;
};

}

std::unique_ptr<IpcLink> makeLink() {
    return std::make_unique<MqLink>();
}
EOF

cat > src/conn_fifo.cpp <<'EOF'
#include "sync_ipc_link.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace {

class FifoLink : public SyncIpcLink {
public:
    ~FifoLink() override { close(); }

    void close() override {
        if (m_rx != -1) { ::close(m_rx); m_rx = -1; }
        if (m_tx != -1) { ::close(m_tx); m_tx = -1; }
        if (m_owner && !m_dir.empty()) {
            unlink(m_pathToClient.c_str());
            unlink(m_pathToHost.c_str());
            rmdir(m_dir.c_str());
            m_dir.clear();
        }
        m_buf.clear();
        m_eof = false;
    }

    int pollFd() const override { return m_rx; }

protected:
    bool doCreateHost(int timeoutMs) override {
        (void)timeoutMs;
        m_owner = true;
        m_dir = "/tmp/lab2_" + std::to_string(getpid());
        if (mkdir(m_dir.c_str(), 0700) < 0 && errno != EEXIST) {
            setError(std::string("mkdir: ") + strerror(errno));
            return false;
        }
        m_pathToClient = m_dir + "/to_client";
        m_pathToHost   = m_dir + "/to_host";

        if (mkfifo(m_pathToClient.c_str(), 0600) < 0 && errno != EEXIST) {
            setError(std::string("mkfifo to_client: ") + strerror(errno));
            return false;
        }
        if (mkfifo(m_pathToHost.c_str(), 0600) < 0 && errno != EEXIST) {
            setError(std::string("mkfifo to_host: ") + strerror(errno));
            return false;
        }

        m_rx = ::open(m_pathToHost.c_str(), O_RDONLY | O_NONBLOCK);
        if (m_rx < 0) {
            setError(std::string("open to_host: ") + strerror(errno));
            return false;
        }
        return true;
    }

    bool doOpenClient(int timeoutMs) override {
        (void)timeoutMs;
        m_owner = false;
        m_dir = "/tmp/lab2_" + std::to_string(getppid());
        m_pathToClient = m_dir + "/to_client";
        m_pathToHost   = m_dir + "/to_host";

        m_rx = ::open(m_pathToClient.c_str(), O_RDONLY | O_NONBLOCK);
        if (m_rx < 0) {
            setError(std::string("open to_client: ") + strerror(errno));
            return false;
        }
        m_tx = ::open(m_pathToHost.c_str(), O_WRONLY | O_NONBLOCK);
        if (m_tx < 0) {
            setError(std::string("open to_host tx: ") + strerror(errno));
            return false;
        }
        return true;
    }

    bool doFinishHost(int timeoutMs) override {
        (void)timeoutMs;
        m_tx = ::open(m_pathToClient.c_str(), O_WRONLY | O_NONBLOCK);
        if (m_tx < 0) {
            setError(std::string("open to_client tx: ") + strerror(errno));
            return false;
        }
        return true;
    }

    WriteStatus doWrite(const std::string& line) override {
        if (m_tx == -1) return WriteStatus::Closed;

        std::string data = line + '\n';
        size_t sent = 0;
        while (sent < data.size()) {
            ssize_t n = ::write(m_tx, data.data() + sent, data.size() - sent);
            if (n > 0) {
                sent += static_cast<size_t>(n);
                continue;
            }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                pollfd p{m_tx, POLLOUT, 0};
                if (poll(&p, 1, 5000) <= 0) {
                    setError("fifo write timeout");
                    return WriteStatus::Busy;
                }
                continue;
            }
            if (n < 0 && errno == EPIPE) return WriteStatus::Closed;
            setError(std::string("write fifo: ") + strerror(errno));
            return WriteStatus::Error;
        }
        return WriteStatus::Ok;
    }

    ReadStatus doRead(std::string& out) override {
        auto extractLine = [&]() -> bool {
            const auto pos = m_buf.find('\n');
            if (pos == std::string::npos) return false;
            out = m_buf.substr(0, pos);
            if (!out.empty() && out.back() == '\r') out.pop_back();
            m_buf.erase(0, pos + 1);
            return true;
        };

        if (extractLine()) return ReadStatus::Line;
        if (m_eof) return ReadStatus::Closed;
        if (m_rx == -1) return ReadStatus::Closed;

        char buf[512];
        for (;;) {
            ssize_t n = ::read(m_rx, buf, sizeof buf);
            if (n > 0) {
                m_buf.append(buf, static_cast<size_t>(n));
            } else if (n == 0) {
                m_eof = true;
                break;
            } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            } else {
                setError(std::string("read fifo: ") + strerror(errno));
                return ReadStatus::Error;
            }
        }

        if (extractLine()) return ReadStatus::Line;
        if (m_eof) return ReadStatus::Closed;
        return ReadStatus::Nothing;
    }

private:
    int m_rx = -1;
    int m_tx = -1;
    bool m_owner = false;
    bool m_eof = false;
    std::string m_dir;
    std::string m_pathToClient;
    std::string m_pathToHost;
    std::string m_buf;
};

}

std::unique_ptr<IpcLink> makeLink() {
    return std::make_unique<FifoLink>();
}
EOF

cat > src/conn_sock.cpp <<'EOF'
#include "sync_ipc_link.h"

#include <cerrno>
#include <cstddef>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

class UnixSockLink : public SyncIpcLink {
public:
    ~UnixSockLink() override { close(); }

    void close() override {
        if (m_fd >= 0) { ::close(m_fd); m_fd = -1; }
        if (m_listenFd >= 0) { ::close(m_listenFd); m_listenFd = -1; }
        m_buf.clear();
        m_eof = false;
    }

    int pollFd() const override { return m_fd; }

protected:
    bool doCreateHost(int timeoutMs) override {
        (void)timeoutMs;
        m_listenFd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (m_listenFd < 0) {
            setError(std::string("socket: ") + strerror(errno));
            return false;
        }

        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        const std::string name = std::string(1, '\0') + "lab2_sock_" + std::to_string(getpid());
        if (name.size() > sizeof(addr.sun_path)) {
            setError("abstract socket name too long");
            return false;
        }
        memcpy(addr.sun_path, name.data(), name.size());
        const socklen_t len = static_cast<socklen_t>(
            offsetof(sockaddr_un, sun_path) + name.size());

        if (::bind(m_listenFd, reinterpret_cast<sockaddr*>(&addr), len) < 0) {
            setError(std::string("bind: ") + strerror(errno));
            return false;
        }
        if (::listen(m_listenFd, 1) < 0) {
            setError(std::string("listen: ") + strerror(errno));
            return false;
        }
        return true;
    }

    bool doOpenClient(int timeoutMs) override {
        (void)timeoutMs;
        const std::string name = std::string(1, '\0') + "lab2_sock_" + std::to_string(getppid());

        int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) {
            setError(std::string("socket: ") + strerror(errno));
            return false;
        }

        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        memcpy(addr.sun_path, name.data(), name.size());
        const socklen_t len = static_cast<socklen_t>(
            offsetof(sockaddr_un, sun_path) + name.size());

        if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), len) < 0) {
            setError(std::string("connect: ") + strerror(errno));
            ::close(fd);
            return false;
        }

        if (!setNonBlocking(fd)) {
            setError(std::string("fcntl: ") + strerror(errno));
            ::close(fd);
            return false;
        }
        m_fd = fd;
        return true;
    }

    bool doFinishHost(int timeoutMs) override {
        pollfd p{m_listenFd, POLLIN, 0};
        if (poll(&p, 1, timeoutMs) <= 0) {
            setError("accept timeout");
            return false;
        }
        m_fd = ::accept(m_listenFd, nullptr, nullptr);
        if (m_fd < 0) {
            setError(std::string("accept: ") + strerror(errno));
            return false;
        }
        ::close(m_listenFd);
        m_listenFd = -1;

        if (!setNonBlocking(m_fd)) {
            setError(std::string("fcntl: ") + strerror(errno));
            return false;
        }
        return true;
    }

    WriteStatus doWrite(const std::string& line) override {
        if (m_fd < 0) return WriteStatus::Closed;

        std::string data = line + '\n';
        size_t sent = 0;
        while (sent < data.size()) {
            ssize_t n = ::send(m_fd, data.data() + sent, data.size() - sent,
                               MSG_NOSIGNAL | MSG_DONTWAIT);
            if (n > 0) {
                sent += static_cast<size_t>(n);
                continue;
            }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                pollfd p{m_fd, POLLOUT, 0};
                if (poll(&p, 1, 5000) <= 0) {
                    setError("sock write timeout");
                    return WriteStatus::Busy;
                }
                continue;
            }
            if (n < 0 && (errno == EPIPE || errno == ECONNRESET)) {
                return WriteStatus::Closed;
            }
            setError(std::string("send: ") + strerror(errno));
            return WriteStatus::Error;
        }
        return WriteStatus::Ok;
    }

    ReadStatus doRead(std::string& out) override {
        auto extractLine = [&]() -> bool {
            const auto pos = m_buf.find('\n');
            if (pos == std::string::npos) return false;
            out = m_buf.substr(0, pos);
            if (!out.empty() && out.back() == '\r') out.pop_back();
            m_buf.erase(0, pos + 1);
            return true;
        };

        if (extractLine()) return ReadStatus::Line;
        if (m_eof) return ReadStatus::Closed;
        if (m_fd < 0) return ReadStatus::Closed;

        char buf[512];
        for (;;) {
            ssize_t n = ::recv(m_fd, buf, sizeof buf, MSG_DONTWAIT);
            if (n > 0) {
                m_buf.append(buf, static_cast<size_t>(n));
            } else if (n == 0) {
                m_eof = true;
                break;
            } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            } else {
                setError(std::string("recv: ") + strerror(errno));
                return ReadStatus::Error;
            }
        }

        if (extractLine()) return ReadStatus::Line;
        if (m_eof) return ReadStatus::Closed;
        return ReadStatus::Nothing;
    }

private:
    static bool setNonBlocking(int fd) {
        const int flags = fcntl(fd, F_GETFL, 0);
        if (flags < 0) return false;
        return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
    }

    int m_fd = -1;
    int m_listenFd = -1;
    bool m_eof = false;
    std::string m_buf;
};

}

std::unique_ptr<IpcLink> makeLink() {
    return std::make_unique<UnixSockLink>();
}
EOF

cat > src/host.cpp <<'EOF'
#include "client_window.h"
#include "host_window.h"
#include "ipc_link.h"
#include "process_sync.h"

#include <QApplication>
#include <csignal>
#include <cstdio>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char** argv) {
    std::signal(SIGPIPE, SIG_IGN);

    ProcessSync sync;
    if (!sync.ok()) {
        std::fprintf(stderr, "sync init failed: %s\n", sync.initError().c_str());
        return 1;
    }

    const pid_t child = fork();
    if (child < 0) {
        std::perror("fork");
        return 1;
    }

    if (child == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);

        auto link = makeLink();
        if (!link->connect(sync, 'C', kSyncTimeoutMs)) {
            std::fprintf(stderr, "client: connect failed: %s\n", link->lastError().c_str());
            _exit(3);
        }

        QApplication app(argc, argv);
        ClientWindow w(*link, getppid());
        w.show();
        return app.exec();
    }

    auto link = makeLink();
    if (!link->connect(sync, 'H', kSyncTimeoutMs)) {
        std::fprintf(stderr, "host: connect failed: %s\n", link->lastError().c_str());
        kill(child, SIGKILL);
        waitpid(child, nullptr, 0);
        return 1;
    }

    QApplication app(argc, argv);
    HostWindow w(*link, child);
    w.show();
    const int rc = app.exec();

    kill(child, SIGKILL);
    waitpid(child, nullptr, 0);
    return rc;
}
EOF

cat > include/host_window.h <<'EOF'
#pragma once
#include <QColor>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QPushButton>
#include <QRadioButton>
#include <QTimer>
#include <sys/types.h>

#include "ipc_link.h"

class HostWindow : public QMainWindow {
    Q_OBJECT
public:
    HostWindow(IpcLink& link, pid_t clientPid, QWidget* parent = nullptr);
    ~HostWindow() override;

private slots:
    void sendMessage();
    void pollIncoming();
    void checkClient();

private:
    void insertLog(qint64 ms, const QString& prefix, const QString& text, const QColor& color);
    void appendSystem(const QString& text);
    void handleLine(const std::string& line);
    void stopCommunication(const QString& reason);

    IpcLink& m_link;
    pid_t m_clientPid;
    long long m_lastClientMsgMs = 0;
    unsigned long long m_nextSeq = 1;

    QListWidget* m_log = nullptr;
    QLineEdit* m_input = nullptr;
    QRadioButton* m_toAll = nullptr;
    QRadioButton* m_toClient = nullptr;
    QPushButton* m_send = nullptr;
    QLabel* m_status = nullptr;
    QTimer* m_pollTimer = nullptr;
    QTimer* m_clientTimer = nullptr;
    bool m_stopped = false;
};
EOF

cat > src/host_window.cpp <<'EOF'
#include "host_window.h"
#include "packet.h"

#include <QHBoxLayout>
#include <QListWidgetItem>
#include <QVBoxLayout>
#include <QWidget>
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>

HostWindow::HostWindow(IpcLink& link, pid_t clientPid, QWidget* parent)
    : QMainWindow(parent), m_link(link), m_clientPid(clientPid)
{
    setWindowTitle("Чат — Хост");
    resize(700, 500);

    auto* central = new QWidget(this);
    auto* vbox = new QVBoxLayout(central);

    m_log = new QListWidget(central);
    vbox->addWidget(m_log);

    m_input = new QLineEdit(central);
    m_input->setPlaceholderText("Сообщение и Enter");
    vbox->addWidget(m_input);

    auto* row = new QHBoxLayout();
    m_toAll    = new QRadioButton("Всем",  central);
    m_toClient = new QRadioButton("Лично", central);
    m_toAll->setChecked(true);
    m_send = new QPushButton("Отправить", central);
    row->addWidget(m_toAll);
    row->addWidget(m_toClient);
    row->addStretch();
    row->addWidget(m_send);
    vbox->addLayout(row);

    m_status = new QLabel("Клиент подключён", central);
    vbox->addWidget(m_status);
    setCentralWidget(central);

    connect(m_send,  &QPushButton::clicked,     this, &HostWindow::sendMessage);
    connect(m_input, &QLineEdit::returnPressed, this, &HostWindow::sendMessage);

    m_pollTimer = new QTimer(this);
    connect(m_pollTimer, &QTimer::timeout, this, &HostWindow::pollIncoming);
    m_pollTimer->start(50);

    m_clientTimer = new QTimer(this);
    connect(m_clientTimer, &QTimer::timeout, this, &HostWindow::checkClient);
    m_clientTimer->start(1000);

    m_lastClientMsgMs = Packet::nowMs();
    appendSystem(QString("Клиент PID %1 присоединился").arg(m_clientPid));
}

HostWindow::~HostWindow() {
    m_pollTimer->stop();
    m_clientTimer->stop();
}

void HostWindow::insertLog(qint64 ms, const QString& prefix, const QString& text, const QColor& color) {
    auto* item = new QListWidgetItem(prefix + text);
    item->setForeground(color);
    const qulonglong seq = m_nextSeq++;
    item->setData(Qt::UserRole, static_cast<qlonglong>(ms));
    item->setData(Qt::UserRole + 1, seq);

    int pos = m_log->count();
    while (pos > 0) {
        const QListWidgetItem* prev = m_log->item(pos - 1);
        const qint64 prevMs = prev->data(Qt::UserRole).toLongLong();
        const qulonglong prevSeq = prev->data(Qt::UserRole + 1).toULongLong();
        if (prevMs < ms || (prevMs == ms && prevSeq <= seq)) break;
        --pos;
    }
    m_log->insertItem(pos, item);
    m_log->scrollToBottom();
}

void HostWindow::appendSystem(const QString& text) {
    insertLog(static_cast<qint64>(Packet::nowMs()), "[система] ", text, Qt::gray);
}

void HostWindow::sendMessage() {
    if (m_stopped) return;
    const QString text = m_input->text();
    if (text.isEmpty()) return;

    Packet p;
    p.sender    = 'H';
    p.recipient = m_toAll->isChecked() ? 'A' : 'C';
    p.kind      = 'T';
    p.sentMs    = Packet::nowMs();
    p.text      = text.toStdString();

    if (m_link.writeLine(p.serialize()) != WriteStatus::Ok) {
        appendSystem("Ошибка отправки");
        return;
    }
    insertLog(static_cast<qint64>(p.sentMs), "[Вы] ", text, Qt::black);
    m_input->clear();
}

void HostWindow::pollIncoming() {
    if (m_stopped) return;
    std::string line;
    for (;;) {
        auto st = m_link.readLine(line);
        if (st == ReadStatus::Nothing) break;
        if (st == ReadStatus::Closed) {
            stopCommunication("Клиент закрыл соединение");
            break;
        }
        if (st == ReadStatus::Error) {
            stopCommunication("Ошибка чтения");
            break;
        }
        handleLine(line);
    }
}

void HostWindow::handleLine(const std::string& line) {
    auto p = Packet::parse(line);
    if (!p) return;
    if (p->kind == 'B') {
        appendSystem("Клиент попрощался");
        return;
    }
    m_lastClientMsgMs = Packet::nowMs();
    const QString text = QString::fromStdString(p->text);
    const qint64 ts = p->sentMs > 0 ? static_cast<qint64>(p->sentMs)
                                    : static_cast<qint64>(Packet::nowMs());
    if (p->recipient == 'A')      insertLog(ts, "[Клиент] ", text, Qt::black);
    else if (p->recipient == 'H') insertLog(ts, "[Клиент→лично] ", text, Qt::darkBlue);
}

void HostWindow::checkClient() {
    if (m_stopped) return;
    int status = 0;
    pid_t r = waitpid(m_clientPid, &status, WNOHANG);
    if (r == m_clientPid) {
        stopCommunication("Клиент завершился");
        return;
    }
    if (Packet::nowMs() - m_lastClientMsgMs > 60000) {
        appendSystem("Клиент неактивен 60 с — SIGKILL");
        kill(m_clientPid, SIGKILL);
        stopCommunication("Клиент остановлен");
    }
}

void HostWindow::stopCommunication(const QString& reason) {
    if (m_stopped) return;
    m_stopped = true;
    m_pollTimer->stop();
    m_clientTimer->stop();
    appendSystem(reason);
}
EOF

cat > include/client_window.h <<'EOF'
#pragma once
#include <QColor>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QPushButton>
#include <QRadioButton>
#include <QTimer>
#include <sys/types.h>

#include "ipc_link.h"

class ClientWindow : public QMainWindow {
    Q_OBJECT
public:
    ClientWindow(IpcLink& link, pid_t hostPid, QWidget* parent = nullptr);
    ~ClientWindow() override;

private slots:
    void sendMessage();
    void pollIncoming();
    void checkHost();

private:
    void insertLog(qint64 ms, const QString& prefix, const QString& text, const QColor& color);
    void appendSystem(const QString& text);
    void handleLine(const std::string& line);
    void stopCommunication(const QString& reason);

    IpcLink& m_link;
    pid_t m_hostPid;
    unsigned long long m_nextSeq = 1;

    QListWidget* m_log = nullptr;
    QLineEdit* m_input = nullptr;
    QRadioButton* m_toAll = nullptr;
    QRadioButton* m_toHost = nullptr;
    QPushButton* m_send = nullptr;
    QLabel* m_status = nullptr;
    QTimer* m_pollTimer = nullptr;
    QTimer* m_hostTimer = nullptr;
    bool m_stopped = false;
};
EOF

cat > src/client_window.cpp <<'EOF'
#include "client_window.h"
#include "packet.h"

#include <QHBoxLayout>
#include <QListWidgetItem>
#include <QVBoxLayout>
#include <QWidget>
#include <cerrno>
#include <csignal>
#include <unistd.h>

ClientWindow::ClientWindow(IpcLink& link, pid_t hostPid, QWidget* parent)
    : QMainWindow(parent), m_link(link), m_hostPid(hostPid)
{
    setWindowTitle("Чат — Клиент");
    resize(700, 500);

    auto* central = new QWidget(this);
    auto* vbox = new QVBoxLayout(central);

    m_log = new QListWidget(central);
    vbox->addWidget(m_log);

    m_input = new QLineEdit(central);
    m_input->setPlaceholderText("Сообщение и Enter");
    vbox->addWidget(m_input);

    auto* row = new QHBoxLayout();
    m_toAll  = new QRadioButton("Всем",  central);
    m_toHost = new QRadioButton("Лично", central);
    m_toAll->setChecked(true);
    m_send = new QPushButton("Отправить", central);
    row->addWidget(m_toAll);
    row->addWidget(m_toHost);
    row->addStretch();
    row->addWidget(m_send);
    vbox->addLayout(row);

    m_status = new QLabel("Соединение с хостом установлено", central);
    vbox->addWidget(m_status);
    setCentralWidget(central);

    connect(m_send,  &QPushButton::clicked,     this, &ClientWindow::sendMessage);
    connect(m_input, &QLineEdit::returnPressed, this, &ClientWindow::sendMessage);

    m_pollTimer = new QTimer(this);
    connect(m_pollTimer, &QTimer::timeout, this, &ClientWindow::pollIncoming);
    m_pollTimer->start(50);

    m_hostTimer = new QTimer(this);
    connect(m_hostTimer, &QTimer::timeout, this, &ClientWindow::checkHost);
    m_hostTimer->start(1000);

    appendSystem("Вы подключились к чату");
}

ClientWindow::~ClientWindow() {
    m_pollTimer->stop();
    m_hostTimer->stop();
}

void ClientWindow::insertLog(qint64 ms, const QString& prefix, const QString& text, const QColor& color) {
    auto* item = new QListWidgetItem(prefix + text);
    item->setForeground(color);
    const qulonglong seq = m_nextSeq++;
    item->setData(Qt::UserRole, static_cast<qlonglong>(ms));
    item->setData(Qt::UserRole + 1, seq);

    int pos = m_log->count();
    while (pos > 0) {
        const QListWidgetItem* prev = m_log->item(pos - 1);
        const qint64 prevMs = prev->data(Qt::UserRole).toLongLong();
        const qulonglong prevSeq = prev->data(Qt::UserRole + 1).toULongLong();
        if (prevMs < ms || (prevMs == ms && prevSeq <= seq)) break;
        --pos;
    }
    m_log->insertItem(pos, item);
    m_log->scrollToBottom();
}

void ClientWindow::appendSystem(const QString& text) {
    insertLog(static_cast<qint64>(Packet::nowMs()), "[система] ", text, Qt::gray);
}

void ClientWindow::sendMessage() {
    if (m_stopped) return;
    const QString text = m_input->text();
    if (text.isEmpty()) return;

    Packet p;
    p.sender    = 'C';
    p.recipient = m_toAll->isChecked() ? 'A' : 'H';
    p.kind      = 'T';
    p.sentMs    = Packet::nowMs();
    p.text      = text.toStdString();

    if (m_link.writeLine(p.serialize()) != WriteStatus::Ok) {
        appendSystem("Ошибка отправки");
        return;
    }
    insertLog(static_cast<qint64>(p.sentMs), "[Вы] ", text, Qt::black);
    m_input->clear();
}

void ClientWindow::pollIncoming() {
    if (m_stopped) return;
    std::string line;
    for (;;) {
        auto st = m_link.readLine(line);
        if (st == ReadStatus::Nothing) break;
        if (st == ReadStatus::Closed) {
            stopCommunication("Хост закрыл соединение");
            break;
        }
        if (st == ReadStatus::Error) {
            stopCommunication("Ошибка чтения");
            break;
        }
        handleLine(line);
    }
}

void ClientWindow::handleLine(const std::string& line) {
    auto p = Packet::parse(line);
    if (!p) return;
    if (p->kind == 'B') {
        appendSystem("Хост попрощался");
        return;
    }
    const QString text = QString::fromStdString(p->text);
    const qint64 ts = p->sentMs > 0 ? static_cast<qint64>(p->sentMs)
                                    : static_cast<qint64>(Packet::nowMs());
    if (p->recipient == 'A')      insertLog(ts, "[Хост] ", text, Qt::black);
    else if (p->recipient == 'C') insertLog(ts, "[Хост→лично] ", text, Qt::darkBlue);
}

void ClientWindow::checkHost() {
    if (m_stopped) return;
    if (kill(m_hostPid, 0) < 0 && errno == ESRCH) {
        stopCommunication("Хост завершился");
    }
}

void ClientWindow::stopCommunication(const QString& reason) {
    if (m_stopped) return;
    m_stopped = true;
    m_pollTimer->stop();
    m_hostTimer->stop();
    appendSystem(reason);
}
EOF

cat > CMakeLists.txt <<'EOF'
cmake_minimum_required(VERSION 3.16)
project(lab2_chat CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

add_compile_definitions(_GNU_SOURCE)
add_compile_options(-Wall -Werror)

find_package(Qt6 COMPONENTS Widgets QUIET)
if(NOT Qt6_FOUND)
    find_package(Qt5 COMPONENTS Widgets REQUIRED)
    set(QT_WIDGETS Qt5::Widgets)
else()
    set(QT_WIDGETS Qt6::Widgets)
endif()

file(GLOB ALL_SOURCES CONFIGURE_DEPENDS src/*.cpp)
file(GLOB ALL_HEADERS CONFIGURE_DEPENDS include/*.h)

set(CONN_SOURCES "")
set(CORE_SOURCES "")
foreach(src IN LISTS ALL_SOURCES)
    get_filename_component(fname "${src}" NAME)
    if(fname MATCHES "^conn_.*\\.cpp$")
        list(APPEND CONN_SOURCES "${src}")
    elseif(fname STREQUAL "host.cpp")
    else()
        list(APPEND CORE_SOURCES "${src}")
    endif()
endforeach()

add_library(chat_core STATIC ${CORE_SOURCES} ${ALL_HEADERS})
target_include_directories(chat_core PUBLIC include)
target_link_libraries(chat_core PUBLIC ${QT_WIDGETS})

foreach(conn_source IN LISTS CONN_SOURCES)
    get_filename_component(code "${conn_source}" NAME_WE)
    string(REGEX REPLACE "^conn_" "" code "${code}")
    add_executable(host_${code} src/host.cpp "${conn_source}")
    target_link_libraries(host_${code} PRIVATE chat_core)
    set_target_properties(host_${code} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR})
endforeach()
EOF

echo "Файлы обновлены."
