#include "chat_server.h"

#include <chrono>
#include <csignal>
#include <unistd.h>

namespace {

long long currentSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

}

ChatServer::ChatServer(Conn& conn, int clientPid, QObject* parent)
    : QObject(parent), conn_(conn), clientPid_(clientPid), running_(false),
      connected_(false), lastClientMessage_(0), sequence_(0) {
}

ChatServer::~ChatServer() {
    stop();
}

void ChatServer::start() {
    running_ = true;
    connected_ = true;
    lastClientMessage_ = currentSeconds();
    reader_ = std::thread(&ChatServer::readLoop, this);
}

void ChatServer::stop() {
    bool wasConnected = connected_.exchange(false);
    running_ = false;
    if (wasConnected) {
        Message leave = makeMessage(MessageType::Leave, static_cast<int>(getpid()), kHostId,
                                    kClientId, ++sequence_, "");
        conn_.write(&leave, sizeof leave);
    }
    conn_.stop();
    if (reader_.joinable()) {
        reader_.join();
    }
}

bool ChatServer::sendGeneral(const QString& text) {
    return sendMessage(MessageType::General, kEveryoneId, text);
}

bool ChatServer::sendPrivate(const QString& text) {
    return sendMessage(MessageType::Private, kClientId, text);
}

bool ChatServer::sendMessage(MessageType type, std::uint32_t recipient, const QString& text) {
    if (!connected_) {
        emit sendFailed("клиент не подключён");
        return false;
    }
    std::string value = text.toStdString();
    if (value.empty()) {
        return false;
    }

    Message message = makeMessage(type, static_cast<int>(getpid()), kHostId, recipient,
                                  ++sequence_, value);
    if (!conn_.write(&message, sizeof message)) {
        QString reason = QString::fromStdString(conn_.error());
        running_ = false;
        connected_ = false;
        emit sendFailed(reason);
        conn_.stop();
        emit clientLeft("связь с клиентом потеряна: " + reason);
        return false;
    }
    emit messageArrived(QString::fromStdString(formatMessage(message)), message.timestamp,
                        static_cast<int>(message.senderId), message.sequence);
    return true;
}

bool ChatServer::clientIdle(int seconds) const {
    if (!connected_) {
        return false;
    }
    return currentSeconds() - lastClientMessage_.load() > seconds;
}

void ChatServer::killIdleClient() {
    if (!connected_) {
        return;
    }
    running_ = false;
    connected_ = false;
    if (clientPid_ > 0) {
        ::kill(clientPid_, SIGKILL);
    }
    conn_.stop();
    emit clientLeft("клиент неактивен, завершён");
}

bool ChatServer::isConnected() const {
    return connected_ && running_;
}

void ChatServer::readLoop() {
    while (running_) {
        Message message {};
        if (!conn_.read(&message, sizeof message)) {
            if (running_.exchange(false)) {
                connected_ = false;
                emit clientLeft("клиент отключился: " +
                                QString::fromStdString(conn_.error()));
            }
            return;
        }

        if (!validMessage(message)) {
            running_ = false;
            connected_ = false;
            emit clientLeft("нарушен протокол обмена");
            conn_.stop();
            return;
        }

        lastClientMessage_ = currentSeconds();

        if (message.type == MessageType::Leave) {
            running_ = false;
            connected_ = false;
            emit clientLeft("клиент завершил сеанс");
            return;
        }
        if (message.type == MessageType::General || message.type == MessageType::Private) {
            emit messageArrived(QString::fromStdString(formatMessage(message)),
                                message.timestamp, static_cast<int>(message.senderId),
                                message.sequence);
        }
    }
}
