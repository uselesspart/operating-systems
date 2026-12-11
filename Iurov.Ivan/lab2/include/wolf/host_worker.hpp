#pragma once

#include "wolf/conn.hpp"

#include <QObject>
#include <QString>

namespace wolf {

class HostWorker : public QObject {
    Q_OBJECT

public:
    explicit HostWorker(Conn* connection, QObject* parent = nullptr);

public slots:
    void requestGoat(int round, int maximum);
    void sendResult(int round, bool alive, bool gameOver);

signals:
    void goatReceived(int round, int value);
    void resultDelivered(int round, bool alive, bool gameOver);
    void failed(const QString& message);

private:
    Conn* connection_;
};

}
