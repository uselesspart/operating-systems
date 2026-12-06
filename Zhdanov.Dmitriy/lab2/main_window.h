#pragma once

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
    void appendLine(const QString& line);
    void clientLeft(const QString& reason);
    void sendFailed(const QString& reason);
    void checkIdle();

private:
    ChatServer* server_;
    QTextEdit* chat_;
    QLineEdit* input_;
    QComboBox* recipient_;
    QPushButton* sendButton_;
    QTimer* idleTimer_;
    int idleTimeout_;
    bool finished_;
};
