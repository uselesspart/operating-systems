#pragma once
#include <QColor>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QPushButton>
#include <QRadioButton>
#include <QTimer>
#include <sys/types.h>

#include "ipc_link.h"

class HostWindow : public QMainWindow {
    Q_OBJECT
public:
    HostWindow(IpcLink& link, pid_t clientPid, QWidget* parent = nullptr);
    ~HostWindow() override;

private slots:
    void sendMessage();
    void pollIncoming();
    void checkClient();

private:
    void insertLog(qint64 ms, const QString& prefix, const QString& text, const QColor& color);
    void appendSystem(const QString& text);
    void handleLine(const std::string& line);
    void stopCommunication(const QString& reason);

    IpcLink& m_link;
    pid_t m_clientPid;
    long long m_lastClientMsgMs = 0;
    unsigned long long m_nextSeq = 1;

    QListWidget* m_log = nullptr;
    QLineEdit* m_input = nullptr;
    QRadioButton* m_toAll = nullptr;
    QRadioButton* m_toClient = nullptr;
    QPushButton* m_send = nullptr;
    QLabel* m_status = nullptr;
    QTimer* m_pollTimer = nullptr;
    QTimer* m_clientTimer = nullptr;
    bool m_stopped = false;
};
