#include "host_window.hpp"

#include <QAbstractItemView>
#include <QCloseEvent>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include <sys/signalfd.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <optional>
#include <random>
#include <thread>
#include <utility>

#include "ipc.hpp"
#include "protocol.hpp"

namespace lab2 {
namespace {

std::string outcomeLabel(Outcome outcome, bool alive) {
    switch (outcome) {
    case Outcome::hidden:
        return "спрятался";
    case Outcome::caught:
        return "попался";
    case Outcome::revived:
        return "воскрес";
    case Outcome::dead:
        return alive ? "жив" : "мёртв";
    }
    return "неизвестно";
}

}  // namespace

class ClientWorker {
 public:
    ClientWorker(HostWindow& host, Session session, pid_t peer)
        : host_(host), session_(session), peer_(peer) {}

    ~ClientWorker() {
        stop();
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    void start() { thread_ = std::thread(&ClientWorker::run, this); }

    void play(int round, int wolf, int players, bool alive) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            turn_ = Turn{round, wolf, players, alive};
        }
        changed_.notify_one();
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
        }
        changed_.notify_one();
    }

 private:
    struct Turn {
        int round = 0;
        int wolf = 0;
        int players = 0;
        bool alive = true;
    };

    void run();
    void exchange(Channel& channel, const Turn& turn);

    HostWindow& host_;
    Session session_;
    pid_t peer_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::optional<Turn> turn_;
    bool stopping_ = false;
    std::thread thread_;
};

void ClientWorker::exchange(Channel& channel, const Turn& turn) {
    channel.Send(MessageKind::round, turn.round, turn.alive ? 1 : 0);
    const Message number = channel.Receive();
    expect(number, MessageKind::number, turn.round);
    if (number.value < 1 || number.value > maximumRoll(turn.alive)) {
        throw IpcError("козлёнок прислал число вне допустимого диапазона");
    }

    const Outcome outcome =
        evaluateRoll(turn.alive, turn.wolf, number.value, turn.players);
    channel.Send(MessageKind::result, turn.round, isAlive(outcome) ? 1 : 0);
    host_.pushEvent(HostWindow::Event{HostWindow::Event::Type::reply, session_.id,
                                      turn.round, number.value, outcome, {}});
}

void ClientWorker::run() {
    try {
        Channel channel(session_, true);
        sendHandshake(peer_, session_.id);
        channel.Connect(peer_);
        expect(channel.Receive(), MessageKind::hello);
        channel.unlinkNames();
        channel.Send(MessageKind::welcome, 0, session_.id);
        host_.pushEvent(HostWindow::Event{HostWindow::Event::Type::joined, session_.id,
                                          0, 0, Outcome::dead, {}});

        while (true) {
            std::optional<Turn> turn;
            bool stopping = false;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                changed_.wait_for(lock, std::chrono::seconds(1),
                                  [this] { return turn_.has_value() || stopping_; });
                stopping = stopping_;
                turn = std::exchange(turn_, std::nullopt);
            }
            if (stopping) {
                channel.Send(MessageKind::stop);
                break;
            }
            if (turn.has_value()) {
                exchange(channel, *turn);
            } else {
                channel.Send(MessageKind::ping);
                expect(channel.Receive(), MessageKind::pong);
            }
        }
        host_.pushEvent(HostWindow::Event{HostWindow::Event::Type::finished, session_.id,
                                          0, 0, Outcome::dead, {}});
    } catch (const std::exception& error) {
        host_.pushEvent(HostWindow::Event{HostWindow::Event::Type::failed, session_.id,
                                          0, 0, Outcome::dead, error.what()});
    }
}

HostWindow::HostWindow(const sigset_t& signalMask, QWidget* parent)
    : QWidget(parent), random_(std::random_device{}()) {
    setWindowTitle(QStringLiteral("Волк и семеро козлят — %1")
                       .arg(QString::fromLatin1(transportName())));
    resize(860, 620);

    const std::string directory = Session{getpid(), 0}.directory();
    struct stat info {};
    if (lstat(directory.c_str(), &info) == 0) {
        if (!S_ISDIR(info.st_mode) || info.st_uid != getuid() ||
            (info.st_mode & 0777) != 0700) {
            throw IpcError("чужой каталог сеанса " + directory);
        }
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }
    if (mkdir(directory.c_str(), 0700) < 0) {
        fail("mkdir " + directory);
    }
    directory_ = std::make_unique<OwnedPath>(directory, true);
    directory_->takeOwnership();

    signalDescriptor_ = signalfd(-1, &signalMask, SFD_NONBLOCK | SFD_CLOEXEC);
    if (signalDescriptor_ < 0) {
        fail("signalfd");
    }

    auto* layout = new QVBoxLayout(this);
    auto* heading = new QLabel(QStringLiteral("Волк и семеро козлят"), this);
    QFont headingFont = heading->font();
    headingFont.setPointSize(18);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    auto* command = new QLabel(
        QStringLiteral("Клиент: ./client_%1 %2")
            .arg(QString::fromLatin1(transportName()))
            .arg(getpid()),
        this);
    command->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(command);

    status_ = new QLabel(QStringLiteral("Ожидание козлят"), this);
    layout->addWidget(status_);

    table_ = new QTableWidget(0, 4, this);
    table_->setHorizontalHeaderLabels(
        {QStringLiteral("Козлёнок"), QStringLiteral("PID"), QStringLiteral("Число"),
         QStringLiteral("Статус")});
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    layout->addWidget(table_, 1);

    summary_ = new QLabel(QStringLiteral("Раундов ещё не было"), this);
    summary_->setWordWrap(true);
    layout->addWidget(summary_);

    log_ = new QPlainTextEdit(this);
    log_->setReadOnly(true);
    log_->setMaximumBlockCount(1000);
    layout->addWidget(log_, 1);

    auto* controls = new QHBoxLayout;
    controls->addWidget(new QLabel(QStringLiteral("Число волка"), this));
    wolfInput_ = new QSpinBox(this);
    wolfInput_->setRange(1, 100);
    wolfInput_->setValue(50);
    controls->addWidget(wolfInput_);
    throwButton_ = new QPushButton(QStringLiteral("Сделать ход"), this);
    controls->addWidget(throwButton_);
    controls->addStretch();
    layout->addLayout(controls);

    setInputEnabled(false);
    inputTimer_ = new QTimer(this);
    inputTimer_->setSingleShot(true);
    inputTimer_->setTimerType(Qt::PreciseTimer);
    connect(inputTimer_, &QTimer::timeout, this, [this] {
        if (inputActive_) {
            startRound(std::uniform_int_distribution<int>(1, 100)(random_), true);
        }
    });
    connect(throwButton_, &QPushButton::clicked, this, [this] {
        if (inputActive_) {
            startRound(wolfInput_->value(), false);
        }
    });

    signalTimer_ = new QTimer(this);
    connect(signalTimer_, &QTimer::timeout, this, [this] { readSignals(); });
    signalTimer_->start(25);

    eventTimer_ = new QTimer(this);
    connect(eventTimer_, &QTimer::timeout, this, [this] { drainEvents(); });
    eventTimer_->start(20);

    logLine(QStringLiteral("Хост запущен, PID %1, транспорт %2")
                .arg(getpid())
                .arg(QString::fromLatin1(transportName())));
}

HostWindow::~HostWindow() {
    closing_ = true;
    if (signalTimer_ != nullptr) {
        signalTimer_->stop();
    }
    if (eventTimer_ != nullptr) {
        eventTimer_->stop();
    }
    stopAll();
    clients_.clear();
    if (directory_ != nullptr) {
        std::error_code error;
        std::filesystem::remove_all(directory_->name(), error);
    }
    if (signalDescriptor_ >= 0) {
        ::close(signalDescriptor_);
    }
}

void HostWindow::pushEvent(Event event) {
    std::lock_guard<std::mutex> lock(queueMutex_);
    events_.push_back(std::move(event));
}

void HostWindow::readSignals() {
    for (int iteration = 0; iteration < 64; ++iteration) {
        signalfd_siginfo info {};
        const ssize_t size = read(signalDescriptor_, &info, sizeof(info));
        if (size < 0 && errno == EAGAIN) {
            return;
        }
        if (size < 0 && errno == EINTR) {
            continue;
        }
        if (size != static_cast<ssize_t>(sizeof(info))) {
            logLine(QStringLiteral("Ошибка чтения signalfd"), true);
            close();
            return;
        }
        if (info.ssi_signo == SIGINT || info.ssi_signo == SIGTERM) {
            close();
            return;
        }
        if (info.ssi_signo != SIGUSR1) {
            continue;
        }
        if (info.ssi_uid != getuid() || info.ssi_code != SI_QUEUE || info.ssi_pid <= 1) {
            continue;
        }
        const pid_t pid = static_cast<pid_t>(info.ssi_pid);
        if (static_cast<int>(info.ssi_int) != transportCode()) {
            try {
                sendHandshake(pid, 0);
            } catch (const std::exception&) {
            }
            continue;
        }
        if (finished_ || closing_) {
            try {
                sendHandshake(pid, 0);
            } catch (const std::exception&) {
            }
            continue;
        }

        bool known = false;
        for (const auto& entry : clients_) {
            if (entry.second.pid == pid) {
                known = true;
                resendHandshake(entry.first);
                break;
            }
        }
        if (!known) {
            registerClient(pid);
        }
    }
}

void HostWindow::registerClient(pid_t pid) {
    const int id = nextId_++;
    Client& client = clients_[id];
    client.pid = pid;
    try {
        client.worker = std::make_unique<ClientWorker>(*this, Session{getpid(), id}, pid);
        client.worker->start();
    } catch (const std::exception& error) {
        clients_.erase(id);
        logLine(QStringLiteral("Не удалось запустить обработчик клиента %1: %2")
                    .arg(id)
                    .arg(QString::fromUtf8(error.what())),
                true);
        try {
            sendHandshake(pid, 0);
        } catch (const std::exception&) {
        }
    }
}

void HostWindow::resendHandshake(int id) {
    const auto client = clients_.find(id);
    if (client == clients_.end()) {
        return;
    }
    try {
        sendHandshake(client->second.pid, id);
    } catch (const std::exception& error) {
        logLine(QStringLiteral("Не удалось повторно ответить клиенту %1: %2")
                    .arg(id)
                    .arg(QString::fromUtf8(error.what())),
                true);
    }
}

void HostWindow::drainEvents() {
    std::vector<Event> events;
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        events.swap(events_);
    }

    for (const Event& event : events) {
        if (closing_) {
            return;
        }
        auto client = clients_.find(event.id);
        if (client == clients_.end()) {
            continue;
        }

        switch (event.type) {
        case Event::Type::joined:
            if (!client->second.ready) {
                client->second.ready = true;
                logLine(QStringLiteral("Козлёнок %1 подключился (PID %2)")
                            .arg(event.id)
                            .arg(client->second.pid));
                updateTable();
                prepareRound();
            }
            break;
        case Event::Type::reply:
            if (!roundRunning_ || event.round != round_ ||
                pending_.find(event.id) == pending_.end()) {
                break;
            }
            client->second.lastNumber = event.number;
            client->second.lastOutcome = event.outcome;
            client->second.alive = isAlive(event.outcome);
            numbers_[event.id] = event.number;
            outcomes_[event.id] = event.outcome;
            pending_.erase(event.id);
            logLine(QStringLiteral("Козлёнок %1: %2 · %3")
                        .arg(event.id)
                        .arg(event.number)
                        .arg(QString::fromUtf8(
                            outcomeLabel(event.outcome, client->second.alive).c_str())));
            updateTable();
            if (pending_.empty()) {
                finishRound();
            }
            break;
        case Event::Type::failed:
            pending_.erase(event.id);
            logLine(QStringLiteral("Козлёнок %1 отключился: %2")
                        .arg(event.id)
                        .arg(QString::fromUtf8(event.reason.c_str())),
                    true);
            clients_.erase(client);
            updateTable();
            if (roundRunning_ && pending_.empty()) {
                finishRound();
            } else {
                prepareRound();
            }
            break;
        case Event::Type::finished:
            break;
        }
    }
}

void HostWindow::prepareRound() {
    if (closing_ || finished_ || roundRunning_ || inputActive_) {
        return;
    }
    const std::size_t ready = std::count_if(
        clients_.begin(), clients_.end(),
        [](const auto& entry) { return entry.second.ready; });
    if (ready == 0) {
        setInputEnabled(false);
        status_->setText(QStringLiteral("Ожидание козлят"));
        allDeadRounds_ = 0;
        return;
    }

    status_->setText(QStringLiteral("Ход %1 · введите число волка или подождите 3 секунды")
                         .arg(round_ + 1));
    setInputEnabled(true);
    inputActive_ = true;
    inputTimer_->start(3000);
}

void HostWindow::startRound(int wolf, bool automatic) {
    if (!inputActive_ || closing_ || finished_) {
        return;
    }
    inputActive_ = false;
    inputTimer_->stop();
    setInputEnabled(false);

    pending_.clear();
    for (const auto& entry : clients_) {
        if (entry.second.ready) {
            pending_.insert(entry.first);
        }
    }
    if (pending_.empty()) {
        prepareRound();
        return;
    }

    ++round_;
    roundRunning_ = true;
    roundPlayers_ = static_cast<int>(pending_.size());
    numbers_.clear();
    outcomes_.clear();
    status_->setText(QStringLiteral("Ход %1 · ожидание чисел козлят").arg(round_));
    logLine(QStringLiteral("Ход %1 · волк: %2 (%3) · козлят: %4")
                .arg(round_)
                .arg(wolf)
                .arg(automatic ? QStringLiteral("случайно") : QStringLiteral("вручную"))
                .arg(roundPlayers_));
    for (const int id : pending_) {
        clients_.at(id).worker->play(round_, wolf, roundPlayers_, clients_.at(id).alive);
    }
}

void HostWindow::finishRound() {
    roundRunning_ = false;
    if (outcomes_.empty()) {
        allDeadRounds_ = 0;
        logLine(QStringLiteral("Ход %1 прерван: никто не ответил").arg(round_), true);
        prepareRound();
        return;
    }

    int hidden = 0;
    int caught = 0;
    int revived = 0;
    int dead = 0;
    for (const auto& [id, outcome] : outcomes_) {
        switch (outcome) {
        case Outcome::hidden:
            ++hidden;
            break;
        case Outcome::caught:
            ++caught;
            break;
        case Outcome::revived:
            ++revived;
            break;
        case Outcome::dead:
            break;
        }
        if (!isAlive(outcome)) {
            ++dead;
        }
    }

    allDeadRounds_ = updateAllDeadStreak(
        allDeadRounds_, dead == static_cast<int>(outcomes_.size()));
    summary_->setText(
        QStringLiteral("Ход %1: спрятались %2 · попались %3 · мертвы %4 · воскресли %5")
            .arg(round_)
            .arg(hidden)
            .arg(caught)
            .arg(dead)
            .arg(revived));
    logLine(QStringLiteral("Итог хода %1: спрятались %2, попались %3, мертвы %4, "
                           "воскресли %5")
                .arg(round_)
                .arg(hidden)
                .arg(caught)
                .arg(dead)
                .arg(revived));

    if (allDeadRounds_ >= 2) {
        finished_ = true;
        status_->setText(QStringLiteral("Игра завершена: все козлята мертвы два хода подряд"));
        logLine(QStringLiteral("Игра завершена"));
        setInputEnabled(false);
        stopAll();
    } else {
        prepareRound();
    }
}

void HostWindow::stopAll() {
    for (auto& entry : clients_) {
        if (entry.second.worker) {
            entry.second.worker->stop();
        }
    }
}

void HostWindow::updateTable() {
    table_->setRowCount(static_cast<int>(clients_.size()));
    int row = 0;
    for (const auto& [id, client] : clients_) {
        table_->setItem(row, 0, new QTableWidgetItem(QString::number(id)));
        table_->setItem(row, 1, new QTableWidgetItem(QString::number(client.pid)));
        table_->setItem(row, 2, new QTableWidgetItem(client.lastNumber == 0
                                                          ? QStringLiteral("—")
                                                          : QString::number(client.lastNumber)));
        const QString status =
            client.lastNumber == 0
                ? QStringLiteral("ожидает")
                : QString::fromUtf8(
                      outcomeLabel(client.lastOutcome, client.alive).c_str());
        table_->setItem(row, 3, new QTableWidgetItem(status));
        ++row;
    }
}

void HostWindow::setInputEnabled(bool enabled) {
    wolfInput_->setEnabled(enabled);
    throwButton_->setEnabled(enabled);
}

void HostWindow::logLine(const QString& message, bool error) {
    log_->appendPlainText(message);
    std::ostream& stream = error ? std::cerr : std::cout;
    stream << message.toStdString() << std::endl;
}

void HostWindow::closeEvent(QCloseEvent* event) {
    if (!closing_) {
        closing_ = true;
        signalTimer_->stop();
        eventTimer_->stop();
        inputActive_ = false;
        inputTimer_->stop();
        setInputEnabled(false);
        status_->setText(QStringLiteral("Завершение работы"));
        stopAll();
        clients_.clear();
    }
    event->accept();
}

}  // namespace lab2