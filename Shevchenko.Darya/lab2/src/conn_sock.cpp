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
