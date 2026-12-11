#pragma once

#include "wolf/game.hpp"

#include <QMainWindow>
#include <sys/types.h>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QThread;
class QTimer;

namespace wolf {

class Conn;
class HostWorker;

class HostWindow : public QMainWindow {
    Q_OBJECT

public:
    HostWindow(Conn* connection, pid_t childPid, QWidget* parent = nullptr);
    ~HostWindow() override;

signals:
    void goatRequested(int round, int maximum);
    void resultReady(int round, bool alive, bool gameOver);

private:
    void startRound();
    void submitWolf(int number);
    void onTick();
    void onGoat(int round, int value);
    void onResult(int round, bool alive, bool gameOver);
    void onFailure(const QString& message);
    void onChildCheck();
    void updateScore();
    void enableInput(bool enabled);
    void finishGame();
    void log(const QString& message);

    Conn* connection_;
    pid_t childPid_;
    HostWorker* worker_;
    QThread* workerThread_;
    QTimer* countdownTimer_;
    QTimer* childTimer_;
    QLabel* connectionLabel_;
    QLabel* roundLabel_;
    QLabel* statusLabel_;
    QLabel* scoreLabel_;
    QSpinBox* wolfInput_;
    QPushButton* throwButton_;
    QPlainTextEdit* logView_;
    Game game_;
    int round_ = 1;
    int wolfNumber_ = 0;
    int secondsLeft_ = 3;
    bool roundRunning_ = false;
    bool finished_ = false;
    bool connected_ = false;
    bool childReaped_ = false;
};

}
