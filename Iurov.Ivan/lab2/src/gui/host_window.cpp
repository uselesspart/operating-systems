#include "wolf/host_window.hpp"

#include "wolf/conn.hpp"
#include "wolf/host_worker.hpp"
#include "wolf/protocol.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <cerrno>
#include <exception>
#include <random>
#include <sys/wait.h>

namespace wolf {
namespace {

QString RoundPrompt(int round, int seconds) {
    return QString("Раунд %1: введите число волка (%2 с)").arg(round).arg(seconds);
}

}

HostWindow::HostWindow(Conn* connection, pid_t childPid, QWidget* parent)
    : QMainWindow(parent),
      connection_(connection),
      childPid_(childPid),
      worker_(new HostWorker(connection)),
      workerThread_(new QThread(this)),
      countdownTimer_(new QTimer(this)),
      childTimer_(new QTimer(this)),
      connectionLabel_(new QLabel("Соединение: ожидание козлёнка")),
      roundLabel_(new QLabel(RoundPrompt(1, 3))),
      statusLabel_(new QLabel("Хост запущен")),
      scoreLabel_(new QLabel("Спрятался: 0 | Пойман: 0 | Мёртв: 0 | Воскрес: 0")),
      wolfInput_(new QSpinBox),
      throwButton_(new QPushButton("Сделать ход")),
      logView_(new QPlainTextEdit) {
    setWindowTitle("Лабораторная 2: Волк и семеро козлят");
    resize(760, 520);

    wolfInput_->setRange(1, 100);
    wolfInput_->setValue(1);
    wolfInput_->setKeyboardTracking(false);
    logView_->setReadOnly(true);

    auto* inputLayout = new QHBoxLayout;
    inputLayout->addWidget(new QLabel("Число волка:"));
    inputLayout->addWidget(wolfInput_);
    inputLayout->addWidget(throwButton_);
    inputLayout->addStretch();

    auto* layout = new QVBoxLayout;
    layout->addWidget(connectionLabel_);
    layout->addWidget(roundLabel_);
    layout->addWidget(statusLabel_);
    layout->addWidget(scoreLabel_);
    layout->addLayout(inputLayout);
    layout->addWidget(logView_);

    auto* central = new QWidget(this);
    central->setLayout(layout);
    setCentralWidget(central);

    connect(throwButton_, &QPushButton::clicked, this, [this]() {
        submitWolf(wolfInput_->value());
    });
    connect(wolfInput_, &QSpinBox::editingFinished, this, [this]() {
        if (wolfInput_->isEnabled() && !roundRunning_) {
            submitWolf(wolfInput_->value());
        }
    });

    connect(this, &HostWindow::goatRequested, worker_, &HostWorker::requestGoat,
            Qt::QueuedConnection);
    connect(this, &HostWindow::resultReady, worker_, &HostWorker::sendResult,
            Qt::QueuedConnection);
    connect(worker_, &HostWorker::goatReceived, this, &HostWindow::onGoat);
    connect(worker_, &HostWorker::resultDelivered, this, &HostWindow::onResult);
    connect(worker_, &HostWorker::failed, this, &HostWindow::onFailure);

    worker_->moveToThread(workerThread_);
    workerThread_->start();

    countdownTimer_->setInterval(1000);
    connect(countdownTimer_, &QTimer::timeout, this, &HostWindow::onTick);

    childTimer_->setInterval(250);
    connect(childTimer_, &QTimer::timeout, this, &HostWindow::onChildCheck);
    childTimer_->start();

    log("Хост запущен, ожидание козлёнка");
    QTimer::singleShot(0, this, [this]() { startRound(); });
}

HostWindow::~HostWindow() {
    finished_ = true;
    countdownTimer_->stop();
    childTimer_->stop();
    connection_->Cancel();
    workerThread_->quit();
    workerThread_->wait();
    delete worker_;
    worker_ = nullptr;
}

void HostWindow::startRound() {
    if (finished_ || childReaped_) {
        return;
    }
    roundRunning_ = false;
    secondsLeft_ = 3;
    roundLabel_->setText(RoundPrompt(round_, secondsLeft_));
    statusLabel_->setText(game_.Alive() ? "Козлёнок жив" : "Козлёнок мёртв");
    enableInput(true);
    wolfInput_->setFocus();
    wolfInput_->selectAll();
    countdownTimer_->start();
}

void HostWindow::submitWolf(int number) {
    if (finished_ || roundRunning_) {
        return;
    }
    if (number < 1 || number > 100) {
        log("Ошибка: число волка должно быть от 1 до 100");
        return;
    }

    countdownTimer_->stop();
    roundRunning_ = true;
    wolfNumber_ = number;
    enableInput(false);
    log(QString("Раунд %1: волк выбросил %2").arg(round_).arg(number));
    roundLabel_->setText("Ожидание броска козлёнка");
    statusLabel_->setText("Ожидание ответа козлёнка");

    const int maximum = game_.Alive() ? 100 : 50;
    emit goatRequested(round_, maximum);
}

void HostWindow::onTick() {
    if (finished_ || roundRunning_) {
        countdownTimer_->stop();
        return;
    }

    --secondsLeft_;
    if (secondsLeft_ <= 0) {
        countdownTimer_->stop();
        static std::mt19937 generator(std::random_device{}());
        std::uniform_int_distribution<int> distribution(1, 100);
        const int number = distribution(generator);
        log(QString("Время ввода истекло, волк бросает случайно: %1").arg(number));
        submitWolf(number);
        return;
    }
    roundLabel_->setText(RoundPrompt(round_, secondsLeft_));
}

void HostWindow::onGoat(int round, int value) {
    if (finished_ || round != round_) {
        return;
    }

    RoundOutcome outcome;
    try {
        outcome = game_.PlayRound(wolfNumber_, value);
    } catch (const std::exception& exception) {
        onFailure(QString::fromUtf8(exception.what()));
        return;
    }

    if (!connected_) {
        connected_ = true;
        connectionLabel_->setText("Соединение: козлёнок подключился");
        log("Козлёнок подключился");
    }

    log(QString("Раунд %1: волк %2, козлёнок %3; спрятались %4, попались %5, мёртвых %6")
            .arg(round_)
            .arg(wolfNumber_)
            .arg(value)
            .arg(outcome.hidden ? 1 : 0)
            .arg(outcome.caught ? 1 : 0)
            .arg(outcome.dead_goats));

    if (outcome.hidden) {
        statusLabel_->setText("Козлёнок спрятался");
    } else if (outcome.caught) {
        statusLabel_->setText("Козлёнок пойман");
    } else if (outcome.revived) {
        statusLabel_->setText("Козлёнок воскрес");
    } else {
        statusLabel_->setText("Козлёнок остаётся мёртвым");
    }
    updateScore();
    emit resultReady(round_, outcome.alive, outcome.game_over);
}

void HostWindow::onResult(int round, bool alive, bool gameOver) {
    if (round != round_) {
        return;
    }
    if (gameOver) {
        finished_ = true;
        finishGame();
        return;
    }

    statusLabel_->setText(alive ? "Козлёнок жив" : "Козлёнок мёртв");
    ++round_;
    QTimer::singleShot(500, this, [this]() { startRound(); });
}

void HostWindow::onFailure(const QString& message) {
    countdownTimer_->stop();
    finished_ = true;
    enableInput(false);
    connectionLabel_->setText("Соединение: ошибка");
    statusLabel_->setText("Ошибка взаимодействия");
    roundLabel_->setText("Работа остановлена");
    log("Ошибка: " + message);
}

void HostWindow::onChildCheck() {
    if (childReaped_) {
        return;
    }

    int status = 0;
    const pid_t result = waitpid(childPid_, &status, WNOHANG);
    if (result == 0) {
        return;
    }
    if (result < 0) {
        if (errno == EINTR) {
            return;
        }
        childReaped_ = true;
        childTimer_->stop();
        return;
    }

    childReaped_ = true;
    childTimer_->stop();
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        connectionLabel_->setText("Соединение: козлёнок завершил работу");
        log("Козлёнок завершил работу");
    } else {
        connectionLabel_->setText("Соединение: козлёнок завершился с ошибкой");
        log("Козлёнок завершился с ошибкой");
        if (!finished_) {
            finished_ = true;
            countdownTimer_->stop();
            enableInput(false);
            statusLabel_->setText("Козлёнок завершился до окончания игры");
        }
    }
}

void HostWindow::updateScore() {
    scoreLabel_->setText(QString("Спрятался: %1 | Пойман: %2 | Мёртв: %3 | Воскрес: %4")
                             .arg(game_.HiddenTotal())
                             .arg(game_.CaughtTotal())
                             .arg(game_.Alive() ? 0 : 1)
                             .arg(game_.RevivedTotal()));
}

void HostWindow::enableInput(bool enabled) {
    wolfInput_->setEnabled(enabled);
    throwButton_->setEnabled(enabled);
}

void HostWindow::finishGame() {
    countdownTimer_->stop();
    enableInput(false);
    statusLabel_->setText("Игра завершена");
    roundLabel_->setText(
        QString("Все козлята мертвы два раунда подряд. Раундов: %1").arg(game_.Round()));
    log("Игра завершена: два раунда подряд без живых козлят");
}

void HostWindow::log(const QString& message) {
    logView_->appendPlainText(message);
}

}
