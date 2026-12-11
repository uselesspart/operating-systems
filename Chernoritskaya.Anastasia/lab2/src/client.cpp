#include "conn.h"
#include "chat_logic.h"

#include <iostream>
#include <cstdio>
#include <cstring>
#include <string>
#include <csignal>
#include <chrono>
#include <thread>
#include <atomic>
#include <ctime>
#include <poll.h>
#include <unistd.h>
#include <cerrno>
#include <cstdlib>
#include <limits>

static std::atomic<bool> g_running{true};
static ChatLogic g_logic;

static void on_signal(int){ g_running = false;}

static ChatMessage toChatMessage(const WireMessage &wm) {
    ChatMessage cm;
    cm.sender = wm.sender;
    cm.recipient = wm.recipient;
    cm.content = wm.content;
    cm.timestamp = std::chrono::system_clock::time_point(std::chrono::duration_cast<std::chrono::system_clock::duration>(std::chrono::milliseconds(wm.timestamp_ms)));
    return cm;
}

static void refreshChat() {
    // Очищаем экран перед повторным выводом истории
    printf("\033[2J\033[H");

    printf("Connected to host\n");
    printf("Private message: @host <text>\n");
    printf("Empty line to quit\n\n");

    for (const auto &msg : g_logic.messages()) {
        std::time_t time = std::chrono::system_clock::to_time_t(msg.timestamp);
        std::tm timeInfo{};
        localtime_r(&time, &timeInfo);
        char timeBuffer[32]{};
        strftime(timeBuffer, sizeof(timeBuffer), "%H:%M:%S", &timeInfo);
        auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(msg.timestamp.time_since_epoch()).count() % 1000;

        if (msg.recipient.empty()) {
            printf("[%s.%03lld] [All] %s: %s\n", timeBuffer, static_cast<long long>(milliseconds), msg.sender.c_str(), msg.content.c_str());
        } else {
            printf("[%s.%03lld] [Private] %s -> %s: %s\n", timeBuffer, static_cast<long long>(milliseconds), msg.sender.c_str(), msg.recipient.c_str(), msg.content.c_str());
        }
    }
    printf("> ");
    fflush(stdout);
}

static bool sendMessage(Conn *conn, const std::string &line) {
    WireMessage msg{};
    msg.type = WireMessage::BROADCAST;

    strncpy(msg.sender, "client", sizeof(msg.sender) - 1);
    std::string content = line;
    if (line.rfind("@host ", 0) == 0) {
        msg.type = WireMessage::PRIVATE;
        strncpy(msg.recipient, "host", sizeof(msg.recipient) - 1);
        content = line.substr(6);
    }
    else if (!line.empty() && line[0] == '@') {
        printf("Unknown recipient. Use @host <text>\n");
        return true;
    }

    if (content.empty()) {
        printf("Message is empty\n");
        return true;
    }

    if (content.size() >= sizeof(msg.content)) {
        printf("Message is too long\n");
        return true;
    }
    strncpy(msg.content, content.c_str(), sizeof(msg.content) - 1);
    msg.timestamp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();

    if (!conn->Write(&msg, sizeof(msg))){
        fprintf(stderr, "Write failed\n");
        return false;
    }
    return true;
}

int main(int argc, char *argv[]) {
    if (argc < 2){
        fprintf(stderr, "Usage: %s <host_pid>\n", argv[0]);
        return 1;
    }
    char *end = nullptr;
    errno = 0;
    long hostPid = std::strtol(argv[1], &end, 10);

    if (errno == ERANGE || end == argv[1] || *end != '\0' || hostPid <= 0 || hostPid > std::numeric_limits<int>::max()) {
        fprintf(stderr, "Invalid host PID\n");
        return 1;
    }

    if (kill(static_cast<pid_t>(hostPid), 0) == -1) {
        perror("Host process unavailable");
        return 1;
    }

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);

    Conn *conn = createConn(argv[1], false);
    if (!conn || conn->HasFailed()) {
        fprintf(stderr, "createConn failed\n");
        delete conn;
        return 1;
    }

    if (!conn->Handshake()) {
        fprintf(stderr, "Handshake failed\n");
        delete conn;
        return 1;
    }
    refreshChat();

    std::thread reader([&]() {
        while (g_running.load()) {
            WireMessage wm{};
            if (conn->Read(&wm, sizeof(wm))) {
                if (wm.type == WireMessage::BROADCAST || wm.type == WireMessage::PRIVATE || wm.type == WireMessage::ACK) {
                    wm.sender[sizeof(wm.sender) - 1] = '\0';
                    wm.recipient[sizeof(wm.recipient) - 1] = '\0';
                    wm.content[sizeof(wm.content) - 1] = '\0';
                    ChatMessage cm = toChatMessage(wm);
                    g_logic.addMessage(cm);
                    refreshChat();
                }
            } else if (conn->HasFailed()) {
                fprintf(stderr, "\nConnection lost\n");
                g_running.store(false);
                break;
            } else std::this_thread::sleep_for(std::chrono::milliseconds(20));

            if (kill(static_cast<pid_t>(hostPid), 0) == -1 && errno == ESRCH) {
                fprintf(stderr, "\nHost disconnected\n");
                g_running.store(false);
                break;
            }
        } 
    });

    std::string line;
    char buffer[256];
    while (g_running.load())
    {
        struct pollfd pfd{STDIN_FILENO, POLLIN, 0};
        int result = poll(&pfd, 1, 100);

        if (result == 0) continue;
        if (result == -1) {
            if (errno == EINTR) continue;
            perror("stdin poll");
            break;
        }
        if (pfd.revents & (POLLERR | POLLNVAL))break;
        if (!(pfd.revents & (POLLIN | POLLHUP)))continue;
        ssize_t n = read(STDIN_FILENO, buffer, sizeof(buffer));
        if (n == 0) {
            if (!line.empty()) sendMessage(conn, line);
            break;
        }

        if (n == -1) {
            if (errno == EINTR) continue;
            perror("stdin read");
            break;
        }

        for (ssize_t i = 0; i < n; ++i)
        {

            if (buffer[i] == '\n') {
                if (line.empty() || !sendMessage(conn, line)) {
                    g_running.store(false);
                    break;
                }
                line.clear();
            } else line += buffer[i];
        }
    }

    g_running.store(false);
    if (reader.joinable()) reader.join();
    delete conn;
    return 0;
}