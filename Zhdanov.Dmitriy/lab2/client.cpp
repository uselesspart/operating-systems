#include "conn.h"
#include "protocol.h"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <unistd.h>

#ifndef CONN_CODE
#error "CONN_CODE is not defined"
#endif

namespace {

bool hostProcess(int pid) {
    std::ifstream comm("/proc/" + std::to_string(pid) + "/comm");
    std::string name;
    if (!std::getline(comm, name)) {
        return false;
    }
    return name.rfind("host_", 0) == 0;
}

void printHelp() {
    std::cout << "Команды: /g текст - общее, /p текст - лично, /q - выход" << std::endl;
    std::cout << "Без команды строка отправляется в общий чат" << std::endl;
}

void readLoop(Conn* conn, std::atomic<bool>* running) {
    while (running->load()) {
        Message message {};
        if (!conn->read(&message, sizeof message)) {
            if (!running->load()) {
                return;
            }
            std::cout << "[система] связь с хостом потеряна: " << conn->error() << std::endl;
            std::cout.flush();
            _exit(1);
        }
        if (!validMessage(message)) {
            std::cout << "[система] некорректное сообщение от хоста" << std::endl;
            std::cout.flush();
            _exit(1);
        }
        if (message.type == MessageType::Leave) {
            std::cout << "[система] хост завершил сеанс" << std::endl;
            std::cout.flush();
            _exit(0);
        }
        if (message.type == MessageType::General || message.type == MessageType::Private) {
            std::cout << formatMessage(message) << std::endl;
        }
    }
}

}

int main(int argc, char* argv[]) {
    std::signal(SIGPIPE, SIG_IGN);

    if (argc != 2) {
        std::cerr << "Использование: " << argv[0] << " pid-хоста" << std::endl;
        return 1;
    }

    char* end = nullptr;
    long value = std::strtol(argv[1], &end, 10);
    if (end == argv[1] || *end != '\0' || value <= 0 || value > 2147483647L) {
        std::cerr << "некорректный pid хоста: " << argv[1] << std::endl;
        return 1;
    }
    int hostPid = static_cast<int>(value);
    if (!hostProcess(hostPid)) {
        std::cerr << "процесс " << hostPid << " не является хостом" << std::endl;
        return 1;
    }

    if (kill(hostPid, SIGUSR1) != 0) {
        std::cerr << "не удалось отправить SIGUSR1: " << std::strerror(errno) << std::endl;
        return 1;
    }

    std::string id = std::string(CONN_CODE) + "_" + std::to_string(hostPid);
    Conn conn(id, false);
    if (!conn.error().empty()) {
        std::cerr << "не удалось подготовить канал: " << conn.error() << std::endl;
        return 1;
    }
    if (!conn.connect()) {
        std::cerr << "не удалось подключиться: " << conn.error() << std::endl;
        return 1;
    }

    std::uint32_t sequence = 0;
    Message join = makeMessage(MessageType::Join, static_cast<int>(getpid()), kClientId, kHostId,
                               ++sequence, "");
    if (!conn.write(&join, sizeof join)) {
        std::cerr << "не удалось отправить приветствие: " << conn.error() << std::endl;
        return 1;
    }

    std::cout << "подключено к хосту " << hostPid << std::endl;
    printHelp();

    std::atomic<bool> running(true);
    std::thread reader(readLoop, &conn, &running);

    bool leaveSent = false;
    std::string line;
    while (true) {
        std::cout << "> " << std::flush;
        if (!std::getline(std::cin, line)) {
            break;
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        if (line == "/q") {
            Message leave = makeMessage(MessageType::Leave, static_cast<int>(getpid()),
                                        kClientId, kHostId, ++sequence, "");
            conn.write(&leave, sizeof leave);
            leaveSent = true;
            break;
        }
        if (line == "/h") {
            printHelp();
            continue;
        }

        MessageType type = MessageType::General;
        std::string text = line;
        if (line.rfind("/g ", 0) == 0) {
            text = line.substr(3);
        } else if (line.rfind("/p ", 0) == 0) {
            type = MessageType::Private;
            text = line.substr(3);
        } else if (line[0] == '/') {
            std::cout << "неизвестная команда" << std::endl;
            continue;
        }

        if (text.empty()) {
            continue;
        }

        std::uint32_t recipient = type == MessageType::Private ? kHostId : kEveryoneId;
        Message message = makeMessage(type, static_cast<int>(getpid()), kClientId, recipient,
                                      ++sequence, text);
        if (!conn.write(&message, sizeof message)) {
            std::cerr << "не удалось отправить сообщение: " << conn.error() << std::endl;
            running = false;
            conn.stop();
            if (reader.joinable()) {
                reader.join();
            }
            return 1;
        }

        std::cout << (type == MessageType::Private ? "[лично] вы: " : "[общее] вы: ") << text
                  << std::endl;
    }

    if (!leaveSent) {
        Message leave = makeMessage(MessageType::Leave, static_cast<int>(getpid()), kClientId,
                                    kHostId, ++sequence, "");
        conn.write(&leave, sizeof leave);
    }

    running = false;
    conn.stop();
    if (reader.joinable()) {
        reader.join();
    }
    return 0;
}
