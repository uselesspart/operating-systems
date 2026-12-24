#include "conn.h"
#include <cerrno>
#include <system_error>
#include <sys/socket.h>
#include <unistd.h>

Conn::Conn() {
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, fd) < 0)
        throw std::system_error(errno, std::generic_category(), "socketpair");
}

void Conn::open(bool host) {
    side = host ? 0 : 1;
    close(fd[1 - side]);
    fd[1 - side] = -1;
}

void Conn::write(const Message& message) {
    if (send(fd[side], &message, sizeof(message), MSG_NOSIGNAL) != sizeof(message))
        throw std::system_error(errno, std::generic_category(), "send");
}

Message Conn::read() {
    Message message{};
    if (recv(fd[side], &message, sizeof(message), 0) != sizeof(message))
        throw std::runtime_error("Не удалось получить пакет из сокета");
    return message;
}

Conn::~Conn() {
    for (int socket : fd)
        if (socket >= 0) close(socket);
}
