#include "conn.hpp"
#include "protocol.hpp"
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <pthread.h>
#include <stdexcept>
#include <random>
#include <string>
#include <sys/types.h>
#include <unistd.h>

int main(int argc, char** argv) {
    if (argc != 3) { std::cerr << "Использование: client_<type> HOST_PID CLIENT_ID\n"; return 2; }
    try {
        const int host_pid = std::stoi(argv[1]);
        const int id = std::stoi(argv[2]);
        if (host_pid <= 0 || id < 1 || id > 64) throw std::runtime_error("Некорректный PID хоста или ID клиента");
        Conn::SetHostPid(host_pid);
        sigset_t set; sigemptyset(&set); sigaddset(&set, SIGUSR2);
        if (pthread_sigmask(SIG_BLOCK, &set, nullptr) != 0) throw std::runtime_error("Не удалось заблокировать SIGUSR2");
        Conn connection(id, false);
        Message hello; hello.type = MessageType::Hello; hello.client_id = id; hello.process_id = static_cast<std::int32_t>(::getpid());
        if (!connection.Write(&hello, sizeof(hello))) throw std::runtime_error("Не удалось отправить приветствие");
        if (::kill(static_cast<pid_t>(host_pid), SIGUSR1) != 0) throw std::runtime_error("Не удалось отправить SIGUSR1");
        timespec timeout{5, 0};
        const int signal_result = sigtimedwait(&set, nullptr, &timeout);
        if (signal_result != SIGUSR2) throw std::runtime_error("Тайм-аут двустороннего знакомства");
        std::mt19937 generator(std::random_device{}());
        for (;;) {
            Message request;
            if (!connection.Read(&request, sizeof(request))) break;
            if (request.magic != kProtocolMagic) throw std::runtime_error("Неверный формат сообщения");
            if (request.type == MessageType::Stop) break;
            if (request.type != MessageType::Round) throw std::runtime_error("Неожиданный тип сообщения");
            std::uniform_int_distribution<int> distribution(1, request.alive ? 100 : 50);
            Message response; response.type = MessageType::Roll; response.client_id = id;
            response.round = request.round; response.value = distribution(generator); response.alive = request.alive;
            if (!connection.Write(&response, sizeof(response))) break;
            Message status;
            if (!connection.Read(&status, sizeof(status))) break;
            if (status.type == MessageType::Stop) break;
            if (status.type != MessageType::Status) throw std::runtime_error("Не получен статус козлёнка");
        }
    } catch (const std::exception& error) { std::cerr << "Клиент: " << error.what() << '\n'; return 1; }
    return 0;
}
