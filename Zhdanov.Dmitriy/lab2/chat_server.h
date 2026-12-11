#pragma once

#include "conn.h"
#include "protocol.h"

#include <QObject>
#include <QString>
#include <QtGlobal>
#include <atomic>
#include <cstdint>
#include <thread>

class ChatServer : public QObject {
    Q_OBJECT

public:
    ChatServer(Conn& conn, int clientPid, QObject* parent = nullptr);
    ~ChatServer() override;

    void start();
    void stop();

    bool sendGeneral(const QString& text);
    bool sendPrivate(const QString& text);
    bool clientIdle(int seconds) const;
    void killIdleClient();
    bool isConnected() const;

signals:
    void messageArrived(const QString& line, qint64 timestamp, int senderId,
                        unsigned int sequence);
    void clientLeft(const QString& reason);
    void sendFailed(const QString& reason);

private:
    bool sendMessage(MessageType type, std::uint32_t recipient, const QString& text);
    void readLoop();

    Conn& conn_;
    int clientPid_;
    std::thread reader_;
    std::atomic<bool> running_;
    std::atomic<bool> connected_;
    std::atomic<long long> lastClientMessage_;
    std::uint32_t sequence_;
};
