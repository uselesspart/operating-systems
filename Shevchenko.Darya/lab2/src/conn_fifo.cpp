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
