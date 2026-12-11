#include "main_window.h"

#include <QCloseEvent>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QStatusBar>
#include <QTextCursor>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QtGlobal>
#include <iostream>
#include <string>
#include <unistd.h>

MainWindow::MainWindow(Conn& conn, int clientPid, QWidget* parent)
    : QMainWindow(parent), server_(nullptr), chat_(nullptr), input_(nullptr),
      recipient_(nullptr), sendButton_(nullptr), idleTimer_(nullptr), idleTimeout_(60),
      finished_(false) {
    setWindowTitle(QString("Чат - хост, pid %1").arg(getpid()));
    resize(640, 420);

    QWidget* central = new QWidget(this);
    QVBoxLayout* layout = new QVBoxLayout(central);
    chat_ = new QTextEdit(central);
    chat_->setReadOnly(true);
    layout->addWidget(chat_);

    QHBoxLayout* bottom = new QHBoxLayout;
    recipient_ = new QComboBox(central);
    recipient_->addItem("Общий чат");
    recipient_->addItem("Клиенту лично");
    input_ = new QLineEdit(central);
    input_->setMaxLength(400);
    input_->setPlaceholderText("Сообщение");
    sendButton_ = new QPushButton("Отправить", central);
    bottom->addWidget(recipient_);
    bottom->addWidget(input_);
    bottom->addWidget(sendButton_);
    layout->addLayout(bottom);
    setCentralWidget(central);

    bool hasTimeout = false;
    int configuredTimeout = qEnvironmentVariableIntValue("CHAT_IDLE_TIMEOUT", &hasTimeout);
    if (hasTimeout && configuredTimeout > 0) {
        idleTimeout_ = configuredTimeout;
    }

    server_ = new ChatServer(conn, clientPid, this);
    connect(sendButton_, &QPushButton::clicked, this, &MainWindow::sendMessage);
    connect(input_, &QLineEdit::returnPressed, this, &MainWindow::sendMessage);
    connect(server_, &ChatServer::messageArrived, this, &MainWindow::addMessage);
    connect(server_, &ChatServer::clientLeft, this, &MainWindow::clientLeft);
    connect(server_, &ChatServer::sendFailed, this, &MainWindow::sendFailed);

    idleTimer_ = new QTimer(this);
    connect(idleTimer_, &QTimer::timeout, this, &MainWindow::checkIdle);
    idleTimer_->start(1000);

    statusBar()->showMessage(QString("Клиент присоединился (pid %1)").arg(clientPid));
    server_->start();}

MainWindow::~MainWindow() {
    if (server_ != nullptr) {
        server_->stop();
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (server_ != nullptr) {
        server_->stop();
    }
    event->accept();
}

void MainWindow::sendMessage() {
    if (finished_ || !server_->isConnected()) {
        return;
    }
    QString text = input_->text().trimmed();
    if (text.isEmpty()) {
        return;
    }

    bool sent = recipient_->currentIndex() == 1 ? server_->sendPrivate(text)
                                                : server_->sendGeneral(text);
    if (sent) {
        input_->clear();
    }
}

void MainWindow::addMessage(const QString& line, qint64 timestamp, int senderId,
                            unsigned int sequence) {
    log_.add(timestamp, senderId, sequence, line.toStdString());
    renderChat();
    std::cout << line.toStdString() << std::endl;
}

void MainWindow::renderChat() {
    chat_->clear();
    for (const std::string& line : log_.lines()) {
        chat_->append(QString::fromStdString(line));
    }
    chat_->moveCursor(QTextCursor::End);
}

void MainWindow::clientLeft(const QString& reason) {
    if (finished_) {
        return;
    }
    finished_ = true;
    idleTimer_->stop();
    input_->setEnabled(false);
    sendButton_->setEnabled(false);
    QString line = "[система] " + reason;
    chat_->append(line);
    std::cout << line.toStdString() << std::endl;
    statusBar()->showMessage(reason);
}

void MainWindow::sendFailed(const QString& reason) {
    QString line = "Не удалось отправить: " + reason;
    statusBar()->showMessage(line);
    std::cerr << line.toStdString() << std::endl;
}

void MainWindow::checkIdle() {
    if (finished_ || !server_->isConnected()) {
        return;
    }
    if (server_->clientIdle(idleTimeout_)) {
        server_->killIdleClient();
    }
}
