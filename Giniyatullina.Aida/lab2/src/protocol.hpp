#pragma once

#include <cstdint>
#include <stdexcept>

#include "conn.hpp"
#include "ipc.hpp"

namespace lab2 {

enum class MessageKind : std::int32_t {
    hello = 1,
    welcome,
    ping,
    pong,
    round,
    number,
    result,
    stop,
};

inline constexpr std::uint32_t kMessageMagic = 0x4C414232;

struct Message {
    std::uint32_t magic = kMessageMagic;
    MessageKind kind = MessageKind::hello;
    std::int32_t round = 0;
    std::int32_t value = 0;
};

static_assert(sizeof(Message) == 16);

class Channel {
 public:
    Channel(const Session& session, bool host)
        : toHost_(session.semaphore("up"), host),
          toClient_(session.semaphore("down"), host),
          connection_(session, host),
          incoming_(host ? toHost_ : toClient_),
          outgoing_(host ? toClient_ : toHost_) {}

    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;

    void Connect(pid_t peer) {
        connection_.Connect(peer, Clock::now() + kIpcTimeout);
    }

    void Send(MessageKind kind, int round = 0, int value = 0) {
        const Message message{kMessageMagic, kind, round, value};
        connection_.Write(&message, sizeof(message), Clock::now() + kIpcTimeout);
        outgoing_.post();
    }

    Message Receive() {
        const Deadline deadline = Clock::now() + kIpcTimeout;
        incoming_.wait(deadline);
        Message message{};
        connection_.Read(&message, sizeof(message), deadline);
        if (message.magic != kMessageMagic) {
            throw IpcError("повреждённое сообщение протокола");
        }
        return message;
    }

    void unlinkNames() {
        toHost_.unlinkName();
        toClient_.unlinkName();
    }

 private:
    NamedSemaphore toHost_;
    NamedSemaphore toClient_;
    Conn connection_;
    NamedSemaphore& incoming_;
    NamedSemaphore& outgoing_;
};

inline void expect(const Message& message, MessageKind kind, int round = -1) {
    if (message.kind != kind || (round >= 0 && message.round != round)) {
        throw IpcError("неожиданное сообщение протокола");
    }
}

}  // namespace lab2