#include "conn.hpp"
#include "game.hpp"
#include "protocol.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <functional>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
#ifdef HAVE_QT
#include <QApplication>
#include <QMainWindow>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QWidget>
#include <QTimer>
#include <QMetaObject>
#include <QSpinBox>
#include <QPushButton>
#include <QLabel>
#endif

namespace {
std::atomic<int> manual_wolf{0};
void signal_handler(int) { /* SIGUSR1 is the client's handshake notification. */ }
int choose_wolf(std::mt19937& rng) {
    for (int attempt = 0; attempt < 60; ++attempt) {
        const int requested = manual_wolf.exchange(0);
        if (requested >= 1 && requested <= 100) return requested;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    std::uniform_int_distribution<int> distribution(1, 100);
    return distribution(rng);
}
struct ClientWorkerState {
    Message request{};
    Message response{};
    bool request_ready{false};
    bool response_ready{false};
    bool stop{false};
    std::string error;
};
void run_game(int count, const std::string& kind, const std::function<void(const std::string&)>& log) {
    const pid_t host_pid = ::getpid();
    log("Хост запущен. PID=" + std::to_string(host_pid) + ", транспорт=" + kind);
    Conn::SetHostPid(host_pid);
    for (int id = 1; id <= count; ++id) {
        const std::string prefix = "/wolf_sem_" + std::to_string(host_pid) + "_" + std::to_string(id);
        (void)::sem_unlink((prefix + "_r").c_str());
        (void)::sem_unlink((prefix + "_w").c_str());
    }
    std::vector<pid_t> children;
    std::vector<std::unique_ptr<Conn>> connections;
    std::vector<int> pipe_fds;
    std::vector<int> alive(static_cast<std::size_t>(count), 1);
    std::mutex workers_mutex;
    std::condition_variable workers_cv;
    std::vector<ClientWorkerState> worker_states(static_cast<std::size_t>(count));
    std::vector<std::thread> client_threads;
    try {
        for (int id = 1; id <= count; ++id) {
            if (kind == "pipe") {
                int to_client[2]; int to_host[2];
                if (::pipe(to_client) != 0 || ::pipe(to_host) != 0) throw std::runtime_error("pipe() failed");
                const pid_t child = ::fork();
                if (child < 0) throw std::runtime_error("fork() failed");
                if (child == 0) {
                    ::close(to_client[1]); ::close(to_host[0]);
                    const std::string r = std::to_string(to_client[0]);
                    const std::string w = std::to_string(to_host[1]);
                    ::setenv(("WOLF_CLIENT_READ_" + std::to_string(id)).c_str(), r.c_str(), 1);
                    ::setenv(("WOLF_CLIENT_WRITE_" + std::to_string(id)).c_str(), w.c_str(), 1);
                    const std::string pid = std::to_string(host_pid); const std::string sid = std::to_string(id);
                    const std::string executable = "./client_pipe";
                    ::execl(executable.c_str(), executable.c_str(), pid.c_str(), sid.c_str(), static_cast<char*>(nullptr));
                    _exit(127);
                }
                ::close(to_client[0]); ::close(to_host[1]);
                const std::string r = std::to_string(to_host[0]); const std::string w = std::to_string(to_client[1]);
                ::setenv(("WOLF_HOST_READ_" + std::to_string(id)).c_str(), r.c_str(), 1);
                ::setenv(("WOLF_HOST_WRITE_" + std::to_string(id)).c_str(), w.c_str(), 1);
                pipe_fds.push_back(to_host[0]); pipe_fds.push_back(to_client[1]);
                children.push_back(child);
            } else {
                // FIFO and socket clients are launched independently by the user.
                children.push_back(0);
            }

        }
        for (int id = 1; id <= count; ++id) connections.emplace_back(std::make_unique<Conn>(id, true));
        for (int i = 0; i < count; ++i) {
            Message hello;
            if (!connections[static_cast<std::size_t>(i)]->Read(&hello, sizeof(hello))) throw std::runtime_error("Клиент отключился во время знакомства");
            if (hello.type != MessageType::Hello || hello.client_id != i + 1) throw std::runtime_error("Ошибка handshake");
            log("Клиент " + std::to_string(i + 1) + " присоединился, PID=" + std::to_string(hello.process_id));
            (void)::kill(static_cast<pid_t>(hello.process_id), SIGUSR2);
        }
        client_threads.reserve(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            client_threads.emplace_back([&, i]() {
                ClientWorkerState& state = worker_states[static_cast<std::size_t>(i)];
                for (;;) {
                    Message request;
                    {
                        std::unique_lock<std::mutex> lock(workers_mutex);
                        workers_cv.wait(lock, [&state]() { return state.request_ready || state.stop; });
                        if (state.stop) return;
                        request = state.request;
                        state.request_ready = false;
                    }
                    Message response;
                    std::string error;
                    if (!connections[static_cast<std::size_t>(i)]->Write(&request, sizeof(request))) error = "не удалось отправить ход";
                    else if (!connections[static_cast<std::size_t>(i)]->Read(&response, sizeof(response))) error = "не удалось получить бросок";
                    else if (response.type != MessageType::Roll || response.client_id != i + 1 || response.round != request.round) error = "некорректный ответ";
                    {
                        std::lock_guard<std::mutex> lock(workers_mutex);
                        state.error = error;
                        state.response = response;
                        state.response_ready = error.empty();
                    }
                    workers_cv.notify_all();
                    if (!error.empty()) return;
                }
            });
        }
        std::mt19937 rng(std::random_device{}());
        int dead_streak = 0;
        for (int round = 1; round <= 1000 && dead_streak < 2; ++round) {
            const int wolf = choose_wolf(rng);
            std::vector<int> rolls(static_cast<std::size_t>(count));
            {
                std::lock_guard<std::mutex> lock(workers_mutex);
                for (int i = 0; i < count; ++i) {
                    ClientWorkerState& state = worker_states[static_cast<std::size_t>(i)];
                    state.request = Message{};
                    state.request.type = MessageType::Round;
                    state.request.client_id = i + 1;
                    state.request.round = round;
                    state.request.value = wolf;
                    state.request.alive = alive[static_cast<std::size_t>(i)];
                    state.request_ready = true;
                    state.response_ready = false;
                    state.error.clear();
                }
            }
            workers_cv.notify_all();
            {
                std::unique_lock<std::mutex> lock(workers_mutex);
                const bool completed = workers_cv.wait_for(lock, std::chrono::seconds(5), [&]() {
                    return std::all_of(worker_states.begin(), worker_states.end(), [](const ClientWorkerState& state) { return state.response_ready || !state.error.empty(); });
                });
                if (!completed) throw std::runtime_error("Тайм-аут ожидания ответа клиентов");
                for (int i = 0; i < count; ++i) {
                    const ClientWorkerState& state = worker_states[static_cast<std::size_t>(i)];
                    if (!state.error.empty()) throw std::runtime_error("Клиент " + std::to_string(i + 1) + ": " + state.error);
                    rolls[static_cast<std::size_t>(i)] = state.response.value;
                }
            }
            const int hide_limit = 70 / count; const int revive_limit = 20 / count;
            int hidden = 0; int caught = 0;
            for (int i = 0; i < count; ++i) {
                const int limit = alive[static_cast<std::size_t>(i)] ? hide_limit : revive_limit;
                const bool success = std::abs(rolls[static_cast<std::size_t>(i)] - wolf) <= limit;
                if (alive[static_cast<std::size_t>(i)]) { if (success) ++hidden; else { ++caught; alive[static_cast<std::size_t>(i)] = 0; } }
                else if (success) alive[static_cast<std::size_t>(i)] = 1;
                Message status; status.type = MessageType::Status; status.client_id = i + 1; status.round = round; status.value = rolls[static_cast<std::size_t>(i)]; status.alive = alive[static_cast<std::size_t>(i)];
                if (!connections[static_cast<std::size_t>(i)]->Write(&status, sizeof(status))) throw std::runtime_error("Не удалось отправить статус");
            }
            const int alive_count = static_cast<int>(std::count(alive.begin(), alive.end(), 1));
            const int dead_count = count - alive_count;
            dead_streak = alive_count == 0 ? dead_streak + 1 : 0;
            log("Раунд " + std::to_string(round) + ": волк=" + std::to_string(wolf) + ", спрятались=" + std::to_string(hidden) + ", попались=" + std::to_string(caught) + ", мёртвых=" + std::to_string(dead_count));
            for (int i = 0; i < count; ++i) log("  Козлёнок " + std::to_string(i + 1) + ": " + std::to_string(rolls[static_cast<std::size_t>(i)]) + (alive[static_cast<std::size_t>(i)] ? " — жив" : " — мёртв"));
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
        log("Игра завершена.");
    } catch (const std::exception& e) { log(std::string("Ошибка: ") + e.what()); }
    if (!client_threads.empty()) {
        {
            std::lock_guard<std::mutex> lock(workers_mutex);
            for (auto& state : worker_states) state.stop = true;
        }
        workers_cv.notify_all();
        for (auto& worker : client_threads) if (worker.joinable()) worker.join();
    }
    for (auto& connection : connections) {
        Message stop; stop.type = MessageType::Stop;
        (void)connection->Write(&stop, sizeof(stop));
    }
    for (pid_t child : children) { if (child > 0) { int status = 0; (void)::waitpid(child, &status, 0); } }
    if (kind == "fifo") for (int id = 1; id <= count; ++id) { const std::string base = "/tmp/wolf_" + std::to_string(host_pid) + "_" + std::to_string(id); (void)::unlink((base + "_in").c_str()); (void)::unlink((base + "_out").c_str()); }
    for (int fd : pipe_fds) (void)::close(fd);
}
}

#ifdef HAVE_QT
int main(int argc, char** argv) {
    struct sigaction action{}; action.sa_handler = signal_handler; sigemptyset(&action.sa_mask); (void)::sigaction(SIGUSR1, &action, nullptr);
    QApplication app(argc, argv);
    QMainWindow window; window.setWindowTitle("Волк и семеро козлят — хост");
    auto* central = new QWidget; auto* layout = new QVBoxLayout(central);
    auto* label = new QLabel("Количество козлят (1–64):"); auto* count = new QSpinBox; count->setRange(1,64); count->setValue(7);
    auto* output = new QTextEdit; output->setReadOnly(true); auto* start = new QPushButton("Начать игру");
    auto* wolf_roll = new QSpinBox; wolf_roll->setRange(0,100); wolf_roll->setSpecialValueText("Случайно (3 секунды)");
    auto* set_roll = new QPushButton("Задать число волка на следующий ход");
    layout->addWidget(label); layout->addWidget(count); layout->addWidget(wolf_roll); layout->addWidget(set_roll); layout->addWidget(start); layout->addWidget(output);
    QObject::connect(set_roll, &QPushButton::clicked, [&](){ manual_wolf.store(wolf_roll->value()); output->append("Задано число волка: " + QString::number(wolf_roll->value())); wolf_roll->setValue(0); }); window.setCentralWidget(central);
    QObject::connect(start, &QPushButton::clicked, [&](){ start->setEnabled(false); const int n=count->value(); std::thread([&,n](){ run_game(n, TRANSPORT_NAME, [&](const std::string& line){ QMetaObject::invokeMethod(output,[output,line](){output->append(QString::fromStdString(line));},Qt::QueuedConnection); }); QMetaObject::invokeMethod(start,[start](){start->setEnabled(true);},Qt::QueuedConnection); }).detach(); });
    output->append("PID хоста: " + QString::number(static_cast<qlonglong>(::getpid())));
    window.resize(760,560); window.show(); return app.exec();
}
#else
int main(int argc, char** argv) {
    if (argc != 3) { std::cerr << "Использование: host_<type> <число_козлят> <pipe|fifo|sock>\n"; return 2; }
    try {
        const int count = std::stoi(argv[1]); const std::string kind = argv[2];
        if (count < 1 || count > 64 || (kind != "pipe" && kind != "fifo" && kind != "sock")) return 2;
        struct sigaction action{}; action.sa_handler = signal_handler; sigemptyset(&action.sa_mask); (void)::sigaction(SIGUSR1,&action,nullptr);
        run_game(count, kind, [](const std::string& line){ std::cout << line << std::endl; });
    } catch (const std::exception& error) { std::cerr << "Ошибка запуска: " << error.what() << '\n'; return 1; }
    return 0;
}
#endif
