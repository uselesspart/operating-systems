#include "conn.h"
#include "main_window.h"
#include "protocol.h"

#include <QApplication>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <iostream>
#include <string>
#include <unistd.h>

#ifndef CONN_CODE
#error "CONN_CODE is not defined"
#endif

namespace {

constexpr int kHandshakeTimeout = 5;

void blockHandshakeSignal() {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    sigprocmask(SIG_BLOCK, &set, nullptr);
}

int waitHandshake() {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);

    struct timespec timeout {};
    timeout.tv_sec = kHandshakeTimeout;

    int result = sigtimedwait(&set, nullptr, &timeout);
    if (result == SIGUSR1) {
        return 1;
    }
    if (result < 0 && errno == EAGAIN) {
        return 0;
    }
    return -1;
}

std::string connectionId() {
    return std::string(CONN_CODE) + "_" + std::to_string(getpid());
}

}

int main(int argc, char* argv[]) {
    std::signal(SIGPIPE, SIG_IGN);
    blockHandshakeSignal();

    if (argc > 1) {
        std::cerr << "Использование: " << argv[0] << std::endl;
        return 1;
    }

    Conn conn(connectionId(), true);
    if (!conn.error().empty()) {
        std::cerr << "не удалось создать канал: " << conn.error() << std::endl;
        return 1;
    }

    std::cout << "хост запущен, pid " << getpid() << std::endl;
    std::cout << "ожидание клиента" << std::endl;

    Message join {};
    int clientPid = 0;
    while (true) {
        int result = waitHandshake();
        if (result == 0) {
            std::cout << "клиент не подключился за 5 секунд, ждём снова" << std::endl;
            continue;
        }
        if (result < 0) {
            std::cerr << "ошибка ожидания сигнала: " << std::strerror(errno) << std::endl;
            return 1;
        }

        if (!conn.accept()) {
            std::cerr << "не удалось принять соединение: " << conn.error() << std::endl;
            return 1;
        }
        if (!conn.read(&join, sizeof join)) {
            std::cerr << "не удалось прочитать приветствие клиента: " << conn.error()
                      << std::endl;
            return 1;
        }
        if (!validMessage(join) || join.type != MessageType::Join) {
            std::cerr << "клиент отправил некорректное приветствие" << std::endl;
            return 1;
        }

        clientPid = join.senderPid;
        break;
    }

    std::cout << "клиент присоединился, pid " << clientPid << std::endl;

    QApplication application(argc, argv);
    MainWindow window(conn, clientPid);
    window.show();
    return application.exec();
}
