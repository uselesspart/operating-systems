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
