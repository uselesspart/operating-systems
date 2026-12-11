#include "ipc.hpp"

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <limits.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

static_assert(sizeof(Message) <= _POSIX_PIPE_BUF);

struct Conn::State {
    pid_t owner = getpid();
    std::string directory;
    std::string up;
    std::string down;
    int input = -1;
    int output = -1;

    State() {
        const char* temp = std::getenv("TMPDIR");
        std::string pattern = temp && *temp ? temp : "/tmp";
        pattern += "/lab2-fifo-XXXXXX";
        std::vector<char> path(pattern.begin(), pattern.end());
        path.push_back('\0');
        if (!mkdtemp(path.data())) systemError("mkdtemp");
        try {
            directory = path.data();
            up = directory + "/up";
            down = directory + "/down";
        } catch (...) {
            rmdir(path.data());
            throw;
        }
    }

    ~State() {
        if (input != -1) ::close(input);
        if (output != -1) ::close(output);
        if (getpid() == owner) {
            unlink(up.c_str());
            unlink(down.c_str());
            rmdir(directory.c_str());
        }
    }
};

Conn::Conn() : state_(std::make_unique<State>()) {}
Conn::~Conn() = default;

void Conn::open(bool host, Shared& shared) {
    auto& state = *state_;
    if (host) {
        if (mkfifo(state.up.c_str(), 0600) == -1 || mkfifo(state.down.c_str(), 0600) == -1) {
            systemError("mkfifo");
        }
    } else {
        waitFor(shared.endpointsReady);
    }
    const int flags = O_NONBLOCK | O_CLOEXEC;
    state.input = ::open((host ? state.up : state.down).c_str(), flags | O_RDONLY);
    if (state.input == -1) systemError("open FIFO input");

    // With nonblocking O_WRONLY the other process must already have a reader.
    if (host) {
        post(shared.endpointsReady);
        waitFor(shared.clientOpened);
    }
    state.output = ::open((host ? state.down : state.up).c_str(), flags | O_WRONLY);
    if (state.output == -1) systemError("open FIFO output");
    if (!host) post(shared.clientOpened);
}

void Conn::close() noexcept {
    state_.reset();
}

void Conn::read(Message& message) {
    ssize_t count;
    do {
        count = ::read(state_->input, &message, sizeof(message));
    } while (count == -1 && errno == EINTR);
    requireMessageSize(count, "read FIFO");
}

void Conn::write(const Message& message) {
    ssize_t count;
    do {
        count = ::write(state_->output, &message, sizeof(message));
    } while (count == -1 && errno == EINTR);
    requireMessageSize(count, "write FIFO");
}
