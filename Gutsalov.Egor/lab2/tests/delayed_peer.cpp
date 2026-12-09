// A real independent IPC peer: preserve the creation time while delaying send.
// It uses the production Channel and the same signal handshake as a client.
#include "chat.hpp"
#include "connection.hpp"
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <unistd.h>

int main(int argc, char** argv) {
    try {
        if (argc != 6 && argc != 7) throw std::runtime_error("Expected host, timestamp, recipient, delay and text");
        const int host = std::stoi(argv[1]);
        const chat::Message outgoing{0, std::stoll(argv[2]), static_cast<int>(getpid()), std::stoi(argv[3]), argv[5]};
        const int delay = std::stoi(argv[4]);
        chat::validate(outgoing);
        chat::block_signals();
        sigset_t acknowledgement;
        sigemptyset(&acknowledgement);
        sigaddset(&acknowledgement, SIGUSR2);
        chat::require(kill(host, SIGUSR1) == 0, "SIGUSR1");
        const timespec timeout{chat::timeout_seconds, 0};
        siginfo_t info{};
        if (sigtimedwait(&acknowledgement, &info, &timeout) != SIGUSR2 ||
            info.si_pid != host || info.si_uid != geteuid() || info.si_value.sival_int != getpid())
            throw std::runtime_error("Handshake failed");
        chat::Channel channel(host, getpid(), false);
        channel.open();
        std::cout << "READY delayed-peer " << getpid() << " " << chat::transport_name() << std::endl;
        std::this_thread::sleep_for(std::chrono::milliseconds(delay));
        channel.write(outgoing);
        const std::atomic<bool> stop{false};
        const auto deadline = chat::Clock::now() + std::chrono::seconds(8);
        while (chat::Clock::now() < deadline) {
            chat::Message incoming;
            if (!channel.read(incoming, stop)) continue;
            std::cout << (incoming.sequence == 0 ? "STATUS " + incoming.text : chat::display(incoming)) << std::endl;
            if (incoming.sequence != 0 && incoming.sender == getpid() && incoming.text == outgoing.text) return 0;
        }
        throw std::runtime_error("Delayed message was not echoed to its sender");
    } catch (const std::exception& error) { std::cerr << "ERROR " << error.what() << '\n'; return 1; }
}
