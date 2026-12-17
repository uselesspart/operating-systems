#include "conn.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <thread>
#include <utility>

namespace lab2 {
namespace {

Fd openFifo(const std::string& path, int flags, Deadline deadline, const char* operation) {
    while (true) {
        const int descriptor = open(path.c_str(), flags | O_CLOEXEC);
        if (descriptor >= 0) {
            return Fd(descriptor);
        }
        if (errno != ENXIO && errno != ENOENT && errno != EINTR) {
            fail(std::string(operation) + " " + path);
        }
        if (Clock::now() >= deadline) {
            throw TimeoutError(operation);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

void makeFifo(OwnedPath& path) {
    if (mkfifo(path.name().c_str(), 0600) < 0) {
        fail("mkfifo " + path.name());
    }
    path.takeOwnership();
}

}  // namespace

struct Conn::State {
    State(const Session& session, bool create)
        : requests(session.path("requests.fifo"), false),
          responses(session.path("responses.fifo"), false),
          host(create) {
        if (create) {
            makeFifo(requests);
            makeFifo(responses);
            input = openFifo(requests.name(), O_RDONLY | O_NONBLOCK,
                             Clock::now() + kIpcTimeout, "открытие FIFO");
        }
    }

    OwnedPath requests;
    OwnedPath responses;
    Fd input;
    Fd output;
    bool host;
};

Conn::Conn(const Session& session, bool create)
    : state_(std::make_unique<State>(session, create)) {}

Conn::~Conn() = default;

void Conn::Connect(pid_t, Deadline deadline) {
    if (state_->host) {
        state_->output = openFifo(state_->responses.name(), O_WRONLY | O_NONBLOCK,
                                  deadline, "открытие FIFO");
        return;
    }

    state_->output = openFifo(state_->requests.name(), O_WRONLY | O_NONBLOCK, deadline,
                              "открытие FIFO");
    state_->input = openFifo(state_->responses.name(), O_RDONLY | O_NONBLOCK, deadline,
                             "открытие FIFO");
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