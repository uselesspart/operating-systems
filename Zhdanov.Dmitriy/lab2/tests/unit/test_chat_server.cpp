#include "check.hpp"
#include "chat_server.h"
#include "conn.h"
#include "protocol.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace {

int waitForHandshake() {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    struct timespec timeout {};
    timeout.tv_sec = 5;
    int result = sigtimedwait(&set, nullptr, &timeout);
    if (result == SIGUSR1) {
        return 1;
    }
    return result < 0 && errno == EAGAIN ? 0 : -1;
}

void stopChild(pid_t child) {
    kill(child, SIGKILL);
    waitpid(child, nullptr, 0);
}

}

int main() {
    std::string id = "test_chat_" + std::to_string(getpid());
    Conn host(id, true);
    if (!host.error().empty()) {
        std::cerr << host.error() << std::endl;
        return 1;
    }

    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    sigprocmask(SIG_BLOCK, &set, nullptr);

    pid_t child = fork();
    if (child < 0) {
        std::cerr << "fork: " << std::strerror(errno) << std::endl;
        return 1;
    }
    if (child == 0) {
        alarm(10);
        if (kill(getppid(), SIGUSR1) != 0) {
            _exit(1);
        }
        Conn client(id, false);
        if (!client.connect()) {
            _exit(2);
        }
        Message join = makeMessage(MessageType::Join, static_cast<int>(getpid()), kClientId,
                                   kHostId, 1, "");
        if (!client.write(&join, sizeof join)) {
            _exit(3);
        }
        Message message {};
        if (!client.read(&message, sizeof message)) {
            _exit(4);
        }
        if (message.type != MessageType::General || std::string(message.text) != "проверка") {
            _exit(5);
        }
        Message leave {};
        if (!client.read(&leave, sizeof leave)) {
            _exit(6);
        }
        if (leave.type != MessageType::Leave) {
            _exit(7);
        }
        _exit(0);
    }

    if (waitForHandshake() != 1) {
        stopChild(child);
        return 1;
    }
    if (!host.accept()) {
        std::cerr << "accept: " << host.error() << std::endl;
        stopChild(child);
        return 1;
    }

    Message join {};
    if (!host.read(&join, sizeof join)) {
        std::cerr << "join: " << host.error() << std::endl;
        stopChild(child);
        return 1;
    }
    if (!validMessage(join) || join.type != MessageType::Join) {
        stopChild(child);
        return 1;
    }

    ChatServer server(host, child, nullptr);
    server.start();
    if (!server.sendGeneral(QString::fromUtf8("проверка"))) {
        std::cerr << "send failed" << std::endl;
        server.stop();
        stopChild(child);
        return 1;
    }
    server.stop();

    int status = 0;
    waitpid(child, &status, 0);
    CHECK(WIFEXITED(status));
    CHECK_EQ(WEXITSTATUS(status), 0);

    return finishTests();
}
