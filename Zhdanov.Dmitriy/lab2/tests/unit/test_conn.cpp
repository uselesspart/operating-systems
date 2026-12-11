#include "check.hpp"
#include "conn.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <iostream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace {

struct Packet {
    int number;
    char text[32];
};

bool writePacket(Conn& conn, int number, const char* text) {
    Packet packet {};
    packet.number = number;
    std::strncpy(packet.text, text, sizeof packet.text - 1);
    return conn.write(&packet, sizeof packet);
}

bool readPacket(Conn& conn, Packet& packet) {
    return conn.read(&packet, sizeof packet);
}

void stopChild(pid_t child) {
    kill(child, SIGKILL);
    waitpid(child, nullptr, 0);
}

}

int main() {
    std::string id = "test_" + std::to_string(getpid());
    Conn host(id, true);
    if (!host.error().empty()) {
        std::cerr << host.error() << std::endl;
        return 1;
    }

    pid_t child = fork();
    if (child < 0) {
        std::cerr << "fork: " << std::strerror(errno) << std::endl;
        return 1;
    }

    if (child == 0) {
        Conn client(id, false);
        if (!client.connect()) {
            std::cerr << "connect: " << client.error() << std::endl;
            _exit(1);
        }

        Packet packet {};
        if (!readPacket(client, packet)) {
            _exit(2);
        }
        if (packet.number != 1 || std::string(packet.text) != "ping") {
            _exit(3);
        }
        if (!writePacket(client, 2, "pong")) {
            _exit(4);
        }
        _exit(0);
    }

    if (!host.accept()) {
        std::cerr << "accept: " << host.error() << std::endl;
        stopChild(child);
        return 1;
    }
    if (!writePacket(host, 1, "ping")) {
        std::cerr << "write: " << host.error() << std::endl;
        stopChild(child);
        return 1;
    }

    Packet reply {};
    if (!readPacket(host, reply)) {
        std::cerr << "read: " << host.error() << std::endl;
        stopChild(child);
        return 1;
    }

    CHECK_EQ(reply.number, 2);
    CHECK_EQ(std::string(reply.text), std::string("pong"));

    int status = 0;
    waitpid(child, &status, 0);
    CHECK(WIFEXITED(status));
    CHECK_EQ(WEXITSTATUS(status), 0);

    return finishTests();
}
