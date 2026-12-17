#include <sys/stat.h>
#include <unistd.h>

#include <charconv>
#include <iostream>
#include <random>
#include <string_view>

#include "ipc.hpp"
#include "protocol.hpp"
#include "rules.hpp"

namespace {

pid_t parseHostPid(std::string_view text) {
    pid_t pid = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), pid);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || pid <= 1 ||
        pid == getpid()) {
        throw lab2::IpcError("укажите корректный PID хоста");
    }
    return pid;
}

void checkHostDirectory(pid_t host) {
    const std::string directory = lab2::Session{host, 0}.directory();
    struct stat info {};
    if (lstat(directory.c_str(), &info) < 0) {
        lab2::fail("хост недоступен " + directory);
    }
    if (!S_ISDIR(info.st_mode) || info.st_uid != getuid() ||
        (info.st_mode & 0777) != 0700) {
        throw lab2::IpcError("некорректный каталог сеанса хоста");
    }
}

void play(lab2::Channel& channel) {
    std::mt19937 random(std::random_device{}());
    int lastRound = 0;
    bool alive = true;

    while (true) {
        const lab2::Message message = channel.Receive();
        switch (message.kind) {
        case lab2::MessageKind::ping:
            lab2::expect(message, lab2::MessageKind::ping);
            channel.Send(lab2::MessageKind::pong);
            break;
        case lab2::MessageKind::stop:
            lab2::expect(message, lab2::MessageKind::stop);
            std::cout << "Хост завершил игру" << std::endl;
            return;
        case lab2::MessageKind::round: {
            if (message.round <= lastRound ||
                message.value != static_cast<int>(alive)) {
                throw lab2::IpcError("некорректное состояние козлёнка в запросе хода");
            }
            lastRound = message.round;
            const int number = lab2::roll(random, alive);
            channel.Send(lab2::MessageKind::number, lastRound, number);
            const lab2::Message result = channel.Receive();
            lab2::expect(result, lab2::MessageKind::result, lastRound);
            if (result.value != 0 && result.value != 1) {
                throw lab2::IpcError("некорректный статус козлёнка");
            }
            alive = result.value == 1;
            std::cout << "Ход " << lastRound << " · число: " << number
                      << " · статус: " << (alive ? "жив" : "мёртв") << std::endl;
            break;
        }
        default:
            throw lab2::IpcError("неожиданное сообщение от хоста");
        }
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Использование: " << argv[0] << " PID_хоста" << std::endl;
        return 2;
    }

    try {
        const pid_t host = parseHostPid(argv[1]);
        const sigset_t signals = lab2::blockSignals(false);
        checkHostDirectory(host);

        const int id = lab2::awaitHandshake(signals, host);
        lab2::Channel channel(lab2::Session{host, id}, false);
        channel.Connect(host);
        channel.Send(lab2::MessageKind::hello);
        const lab2::Message welcome = channel.Receive();
        lab2::expect(welcome, lab2::MessageKind::welcome);
        if (welcome.value != id) {
            throw lab2::IpcError("хост вернул чужой идентификатор козлёнка");
        }

        std::cout << "Подключился как козлёнок " << id << " · "
                  << lab2::transportName() << std::endl;
        play(channel);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Ошибка клиента: " << error.what() << std::endl;
        return 1;
    }
}