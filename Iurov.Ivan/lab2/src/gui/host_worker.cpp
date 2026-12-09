#include "wolf/host_worker.hpp"

#include "wolf/protocol.hpp"

#include <QString>

namespace wolf {

HostWorker::HostWorker(Conn* connection, QObject* parent)
    : QObject(parent), connection_(connection) {}

void HostWorker::requestGoat(int round, int maximum) {
    const Message request{RoundStart, round, maximum, 0};
    if (!connection_->Write(&request, sizeof(request))) {
        emit failed(QString::fromStdString(connection_->Error()));
        return;
    }

    Message response{};
    if (!connection_->Read(&response, sizeof(response))) {
        emit failed(QString::fromStdString(connection_->Error()));
        return;
    }
    if (response.type != GoatThrow || response.round != round || response.value < 1 ||
        response.value > maximum || response.flag != 0) {
        emit failed(QString::fromUtf8("козлёнок прислал некорректное сообщение"));
        return;
    }
    emit goatReceived(round, response.value);
}

void HostWorker::sendResult(int round, bool alive, bool gameOver) {
    const Message result{RoundResult, round, alive ? 1 : 0, gameOver ? 1 : 0};
    if (!connection_->Write(&result, sizeof(result))) {
        emit failed(QString::fromStdString(connection_->Error()));
        return;
    }
    emit resultDelivered(round, alive, gameOver);
}

}
