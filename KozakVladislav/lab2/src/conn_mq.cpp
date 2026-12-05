#include "ipc.hpp"

#include <cerrno>
#include <fcntl.h>
#include <mqueue.h>
#include <string>
#include <unistd.h>

struct Conn::State {
    std::string prefix = "/lab2-mq-" + std::to_string(getpid()) + "-" +
                         std::to_string(Clock::now().time_since_epoch().count());
    std::string up = prefix + "-up";
    std::string down = prefix + "-down";
    mqd_t input = -1;
    mqd_t output = -1;
    bool createdUp = false;
    bool createdDown = false;

    ~State() {
        if (input != -1) mq_close(input);
        if (output != -1) mq_close(output);
        if (createdUp) mq_unlink(up.c_str());
        if (createdDown) mq_unlink(down.c_str());
    }
};

Conn::Conn() : state_(std::make_unique<State>()) {}
Conn::~Conn() = default;

void Conn::open(bool host, Shared& shared) {
    auto& state = *state_;
    const int flags = O_NONBLOCK | O_CLOEXEC;
    if (host) {
        mq_attr attributes{};
        attributes.mq_maxmsg = 1;
        attributes.mq_msgsize = sizeof(Message);
        state.input = mq_open(state.up.c_str(), flags | O_RDONLY | O_CREAT | O_EXCL,
                              0600, &attributes);
        if (state.input == -1) systemError("mq_open: up");
        state.createdUp = true;
        state.output = mq_open(state.down.c_str(), flags | O_WRONLY | O_CREAT | O_EXCL,
                               0600, &attributes);
        if (state.output == -1) systemError("mq_open: down");
        state.createdDown = true;
        post(shared.endpointsReady);
        waitFor(shared.clientOpened);

        // Once both sides have descriptors, the queues can live without names.
        if (mq_unlink(state.up.c_str()) == -1) systemError("mq_unlink: up");
        state.createdUp = false;
        if (mq_unlink(state.down.c_str()) == -1) systemError("mq_unlink: down");
        state.createdDown = false;
    } else {
        waitFor(shared.endpointsReady);
        state.input = mq_open(state.down.c_str(), flags | O_RDONLY);
        if (state.input == -1) systemError("mq_open: down");
        state.output = mq_open(state.up.c_str(), flags | O_WRONLY);
        if (state.output == -1) systemError("mq_open: up");
        post(shared.clientOpened);
    }
}

void Conn::close() noexcept {
    state_.reset();
}

void Conn::read(Message& message) {
    ssize_t count;
    do {
        count = mq_receive(state_->input, reinterpret_cast<char*>(&message),
                           sizeof(message), nullptr);
    } while (count == -1 && errno == EINTR);
    requireMessageSize(count, "mq_receive");
}

void Conn::write(const Message& message) {
    while (mq_send(state_->output, reinterpret_cast<const char*>(&message),
                   sizeof(message), 0) == -1) {
        if (errno != EINTR) systemError("mq_send");
    }
}
