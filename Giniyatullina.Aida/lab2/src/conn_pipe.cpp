#include "conn.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <utility>

namespace lab2 {
namespace {

constexpr std::size_t kDescriptorCount = 2;

void sendDescriptors(int socket, const int fds[kDescriptorCount], Deadline deadline) {
    char marker = 'D';
    iovec payload{&marker, 1};
    alignas(cmsghdr) char control[CMSG_SPACE(kDescriptorCount * sizeof(int))]{};
    msghdr message{};
    message.msg_iov = &payload;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);

    cmsghdr* header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(kDescriptorCount * sizeof(int));
    std::memcpy(CMSG_DATA(header), fds, kDescriptorCount * sizeof(int));

    while (true) {
        waitFd(socket, POLLOUT, deadline, "передача дескрипторов pipe");
        const ssize_t sent = sendmsg(socket, &message, MSG_NOSIGNAL);
        if (sent == 1) {
            return;
        }
        if (sent < 0 && (errno == EINTR || errno == EAGAIN)) {
            continue;
        }
        fail("sendmsg SCM_RIGHTS");
    }
}

void receiveDescriptors(int socket, int fds[kDescriptorCount], Deadline deadline) {
    char marker = 0;
    iovec payload{&marker, 1};
    alignas(cmsghdr) char control[CMSG_SPACE(kDescriptorCount * sizeof(int))]{};
    msghdr message{};
    message.msg_iov = &payload;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);

    while (true) {
        waitFd(socket, POLLIN, deadline, "получение дескрипторов pipe");
        const ssize_t received = recvmsg(socket, &message, MSG_CMSG_CLOEXEC);
        if (received < 0 && (errno == EINTR || errno == EAGAIN)) {
            continue;
        }
        if (received != 1) {
            fail("recvmsg SCM_RIGHTS");
        }
        break;
    }

    if ((message.msg_flags & (MSG_CTRUNC | MSG_TRUNC)) != 0) {
        throw IpcError("дескрипторы pipe переданы не полностью");
    }

    std::size_t count = 0;
    for (cmsghdr* header = CMSG_FIRSTHDR(&message); header != nullptr;
         header = CMSG_NXTHDR(&message, header)) {
        if (header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS) {
            continue;
        }
        const std::size_t size = header->cmsg_len - CMSG_LEN(0);
        const std::size_t available = size / sizeof(int);
        for (std::size_t index = 0; index < available && count < kDescriptorCount;
             ++index) {
            int descriptor = -1;
            std::memcpy(&descriptor, CMSG_DATA(header) + index * sizeof(int),
                        sizeof(int));
            fds[count++] = descriptor;
        }
    }
    if (marker != 'D' || count != kDescriptorCount) {
        throw IpcError("некорректная передача дескрипторов pipe");
    }
}

}  // namespace

struct Conn::State {
    State(const Session& session, bool create)
        : session(session),
          path(session.path("pipe.sock"), false),
          listener(create ? listenUnix(path, SOCK_SEQPACKET) : Fd{}),
          host(create) {}

    Session session;
    OwnedPath path;
    Fd listener;
    Fd input;
    Fd output;
    bool host;
};

Conn::Conn(const Session& session, bool create)
    : state_(std::make_unique<State>(session, create)) {}

Conn::~Conn() = default;

void Conn::Connect(pid_t peer, Deadline deadline) {
    if (state_->host) {
        Fd service = acceptUnix(state_->listener.get(), peer, deadline);
        int descriptors[kDescriptorCount]{};
        if (pipe2(descriptors, O_CLOEXEC | O_NONBLOCK) < 0) {
            fail("pipe2 host->client");
        }
        Fd toClientRead(descriptors[0]);
        Fd toClientWrite(descriptors[1]);
        if (pipe2(descriptors, O_CLOEXEC | O_NONBLOCK) < 0) {
            fail("pipe2 client->host");
        }
        Fd fromClientRead(descriptors[0]);
        Fd fromClientWrite(descriptors[1]);

        const int transferred[kDescriptorCount] = {toClientRead.get(),
                                                    fromClientWrite.get()};
        sendDescriptors(service.get(), transferred, deadline);

        state_->input = std::move(fromClientRead);
        state_->output = std::move(toClientWrite);
        state_->listener = Fd{};
        return;
    }

    Fd service = connectUnix(state_->path, SOCK_SEQPACKET, peer, deadline);
    int descriptors[kDescriptorCount]{};
    receiveDescriptors(service.get(), descriptors, deadline);
    state_->input = Fd(descriptors[0]);
    state_->output = Fd(descriptors[1]);
}

void Conn::Read(void* buffer, std::size_t count, Deadline deadline) {
    readAll(state_->input.get(), buffer, count, deadline);
}

void Conn::Write(const void* buffer, std::size_t count, Deadline deadline) {
    writeAll(state_->output.get(), buffer, count, deadline);
}

const char* transportName() {
    return LAB_TRANSPORT;
}

}  // namespace lab2