#pragma once

#include "chat_log.h"
#include "chat_server.h"

#include <QMainWindow>

class QCloseEvent;
class QComboBox;
class QLineEdit;
class QPushButton;
class QTextEdit;
class QTimer;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(Conn& conn, int clientPid, QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void sendMessage();
    void addMessage(const QString& line, qint64 timestamp, int senderId, unsigned int sequence);
    void clientLeft(const QString& reason);
    void sendFailed(const QString& reason);
    void checkIdle();

private:
    void renderChat();

    ChatServer* server_;
    ChatLog log_;
    QTextEdit* chat_;
    QLineEdit* input_;
    QComboBox* recipient_;
    QPushButton* sendButton_;
    QTimer* idleTimer_;
    int idleTimeout_;
    bool finished_;
};
