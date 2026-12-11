#include "ipc.hpp"
#include "process.hpp"
#include "window.hpp"

#include <csignal>
#include <exception>
#include <iostream>
#include <sys/prctl.h>
#include <unistd.h>

namespace {
volatile std::sig_atomic_t interrupted = 0;

void onSignal(int) {
    interrupted = 1;
}

void setHandler(int signal, void (*handler)(int)) {
    struct sigaction action{};
    action.sa_handler = handler;
    sigemptyset(&action.sa_mask);
    if (sigaction(signal, &action, nullptr) == -1) systemError("sigaction");
}
}

int main(int argc, char** argv) {
    try {
        setHandler(SIGPIPE, SIG_IGN);
        setHandler(SIGINT, onSignal);
        setHandler(SIGTERM, onSignal);

        SharedMemory memory;
        Conn connection;
        const auto parent = getpid();
        const auto pid = fork();
        if (pid == -1) systemError("fork");

        if (pid == 0) {
            memory.disown();
            setHandler(SIGINT, SIG_DFL);
            setHandler(SIGTERM, SIG_DFL);
            if (prctl(PR_SET_PDEATHSIG, SIGKILL) == -1) systemError("prctl");
            if (getppid() != parent) return 1;
            connection.open(false, memory.get());
            return runWindow(argc, argv, connection, memory.get(), nullptr, interrupted);
        }

        ChildProcess child(pid);
        connection.open(true, memory.get());
        return runWindow(argc, argv, connection, memory.get(), &child, interrupted);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
