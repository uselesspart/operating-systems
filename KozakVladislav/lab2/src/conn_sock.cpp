#include "ipc.hpp"

#include <cerrno>
#include <sys/socket.h>
#include <unistd.h>

struct Conn::State {
    int sockets[2] = {-1, -1};
    int active = -1;

    ~State() {
        for (int socket : sockets) {
            if (socket != -1) ::close(socket);
        }
    }
};

Conn::Conn() : state_(std::make_unique<State>()) {
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC,
                   0, state_->sockets) == -1) {
        systemError("socketpair");
    }
}

Conn::~Conn() = default;

void Conn::open(bool host, Shared&) {
    state_->active = state_->sockets[host ? 0 : 1];
    int& unused = state_->sockets[host ? 1 : 0];
    ::close(unused);
    unused = -1;
}

void Conn::close() noexcept {
    state_.reset();
}

void Conn::read(Message& message) {
    ssize_t count;
    do {
        count = recv(state_->active, &message, sizeof(message), MSG_TRUNC);
    } while (count == -1 && errno == EINTR);
    requireMessageSize(count, "recv socket");
}

void Conn::write(const Message& message) {
    ssize_t count;
    do {
        count = send(state_->active, &message, sizeof(message), MSG_NOSIGNAL);
    } while (count == -1 && errno == EINTR);
    requireMessageSize(count, "send socket");
}
