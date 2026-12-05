#include "chat.hpp"
#include "process.hpp"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace {
using namespace std::chrono_literals;
constexpr int count = 24;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <class Predicate>
void eventually(Predicate predicate, const char* error) {
    const auto deadline = Clock::now() + 8s;
    while (!predicate()) {
        check(Clock::now() < deadline, error);
        std::this_thread::sleep_for(2ms);
    }
}

std::string text(Sender sender, int index) {
    return (sender == Sender::host ? "Хост " : "Клиент ") + std::to_string(index);
}

void fill(Chat& chat, Sender sender) {
    for (int i = 0; i < count; ++i) {
        chat.submit(text(sender, i), i % 2 == 1);
    }
    chat.submit(std::string(textLimit, '#'), true);
}

void verify(const Chat& chat) {
    const auto& history = chat.history();
    check(history.size() == 2 * (count + 1), "Не все сообщения доставлены");
    check(history.front().sender == Sender::client, "Более раннее сообщение потеряло своё место");

    int host = 0;
    int client = 0;
    std::int64_t previous = 0;
    for (const auto& message : history) {
        auto& index = message.sender == Sender::host ? host : client;
        const bool boundary = index == count;
        const std::string expected = boundary ? std::string(textLimit, '#')
                                              : text(message.sender, index);
        check(std::string(message.text, message.size) == expected, "Ошибка текста или порядка");
        check(message.personal == (boundary || index % 2 == 1), "Ошибка адресации");
        check(message.sentAt >= previous, "Нарушена хронология между отправителями");
        previous = message.sentAt;
        ++index;
    }
    check(host == count + 1 && client == count + 1, "Ошибка двусторонней передачи");
}

void receiveAll(Chat& chat) {
    eventually([&] {
        chat.tick();
        return chat.history().size() == 2 * (count + 1);
    }, "История чата не заполнилась");
    verify(chat);
}

void exchange() {
    SharedMemory memory;
    Conn conn;
    auto& shared = memory.get();
    const auto pid = fork();
    if (pid == -1) systemError("fork");

    if (pid == 0) {
        memory.disown();
        conn.open(false, shared);
        Chat chat(conn, shared, false);
        fill(chat, Sender::client);
        receiveAll(chat);
        return;
    }

    ChildProcess child(pid);
    conn.open(true, shared);
    Chat chat(conn, shared, true);
    // Let the client send first, but queue local messages before displaying it.
    eventually([&] {
        int value;
        if (sem_getvalue(&shared.toHost.ready, &value) == -1) systemError("sem_getvalue");
        return value > 0;
    }, "Клиент не опубликовал первое сообщение");
    fill(chat, Sender::host);
    receiveAll(chat);

    std::optional<int> status;
    eventually([&] {
        if ((status = child.reap())) return true;
        chat.tick();
        return false;
    }, "Клиент не завершился");
    check(WIFEXITED(*status) && WEXITSTATUS(*status) == 0, "Клиент закончил с ошибкой");
}

template <class Operation>
void expectTimeout(Operation operation) {
    const auto start = Clock::now();
    bool timedOut = false;
    try {
        operation();
    } catch (const std::system_error& error) {
        if (error.code() != std::errc::timed_out) throw;
        timedOut = true;
    }
    const auto elapsed = Clock::now() - start;
    check(timedOut && elapsed >= syncTimeout && elapsed < 7s,
          "Ожидался тайм-аут синхронизации через пять секунд");
}

void acknowledgementTimeout() {
    SharedMemory memory;
    Conn conn;
    auto& shared = memory.get();
    const auto pid = fork();
    if (pid == -1) systemError("fork");
    if (pid == 0) {
        memory.disown();
        conn.open(false, shared);
        std::this_thread::sleep_for(10s);
        return;
    }

    ChildProcess child(pid);
    conn.open(true, shared);
    Chat chat(conn, shared, true);
    chat.submit("Без подтверждения", false);
    expectTimeout([&] {
        eventually([&] { chat.tick(); return false; }, "Нет ошибки ожидания подтверждения");
    });
    child.signal(SIGKILL);
    std::optional<int> status;
    eventually([&] { return (status = child.reap()).has_value(); },
               "Клиент остался после SIGKILL");
    check(WIFSIGNALED(*status) && WTERMSIG(*status) == SIGKILL, "Неожиданное завершение клиента");
}
}

int main() {
    std::signal(SIGPIPE, SIG_IGN);
    const auto testProcess = getpid();
    try {
        exchange();
        if (getpid() != testProcess) return 0;
        acknowledgementTimeout();
        if (getpid() != testProcess) return 0;
        SharedMemory memory;
        expectTimeout([&] { waitFor(memory.get().endpointsReady); });
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
