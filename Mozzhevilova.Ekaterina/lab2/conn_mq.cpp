#include "conn.h"
#include <cerrno>
#include <system_error>
#include <mqueue.h>
#include <unistd.h>

Conn::Conn() {
    const auto prefix = "/chat-" + std::to_string(getpid());
    name[0] = prefix + "-host";
    name[1] = prefix + "-client";
}

void Conn::open(bool host) {
    side = host ? 0 : 1;
    mq_attr attr{};
    attr.mq_maxmsg = 1;
    attr.mq_msgsize = sizeof(Message);
    for (int i = 0; i < 2; ++i) {
        int flags = O_NONBLOCK | (i == side ? O_RDONLY : O_WRONLY);
        if (host) flags |= O_CREAT | O_EXCL;
        fd[i] = mq_open(name[i].c_str(), flags, 0600, &attr);
        if (fd[i] < 0) throw std::system_error(errno, std::generic_category(), "mq_open");
    }
}

void Conn::write(const Message& message) {
    if (mq_send(fd[1 - side], reinterpret_cast<const char*>(&message), sizeof(message), 0) < 0)
        throw std::system_error(errno, std::generic_category(), "mq_send");
}

Message Conn::read() {
    Message message{};
    if (mq_receive(fd[side], reinterpret_cast<char*>(&message), sizeof(message), nullptr) != sizeof(message))
        throw std::runtime_error("Не удалось прочитать сообщение из очереди");
    return message;
}

Conn::~Conn() {
    for (int i = 0; i < 2; ++i) {
        if (fd[i] < 0) continue;
        mq_close(fd[i]);
        if (side == 0) mq_unlink(name[i].c_str());
    }
}
