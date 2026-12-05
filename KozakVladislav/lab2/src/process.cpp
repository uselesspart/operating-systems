#include "process.hpp"
#include "ipc.hpp"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <sys/wait.h>
#include <thread>

using namespace std::chrono_literals;

std::optional<int> ChildProcess::reap() {
    if (pid_ <= 0) return std::nullopt;

    int status;
    const pid_t result = waitpid(pid_, &status, WNOHANG);
    if (result == 0 || (result == -1 && errno == EINTR)) return std::nullopt;
    if (result == -1) {
        if (errno == ECHILD) pid_ = -1;
        systemError("waitpid");
    }
    pid_ = -1;
    return status;
}

void ChildProcess::signal(int number) const {
    if (pid_ > 0 && kill(pid_, number) == -1 && errno != ESRCH) systemError("kill");
}

ChildProcess::~ChildProcess() {
    if (pid_ <= 0) return;
    try {
        signal(SIGTERM);
        const auto deadline = Clock::now() + 300ms;
        while (Clock::now() < deadline) {
            if (reap()) return;
            std::this_thread::sleep_for(10ms);
        }
        signal(SIGKILL);
        while (waitpid(pid_, nullptr, 0) == -1) {
            if (errno != EINTR) systemError("waitpid");
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
}
