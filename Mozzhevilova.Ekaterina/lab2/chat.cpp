#include "chat.h"
#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>

#ifdef CHAT_TEST
#include "tests/scenarios.h"
#endif

static bool take(sem_t& semaphore) {
    if (sem_trywait(&semaphore) == 0) return true;
    if (errno == EAGAIN || errno == EINTR) return false;
    throw std::runtime_error("Ошибка чтения семафора");
}

static void notify(sem_t& semaphore) {
    if (sem_post(&semaphore) < 0) throw std::runtime_error("Ошибка записи семафора");
}

static void append(QListWidget& history, const Message& message, bool fromHost) {
    QString time = QDateTime::fromMSecsSinceEpoch(message.time).toString("HH:mm:ss.zzz");
    QString sender = fromHost ? "Хост" : "Клиент";
    QString target = message.personal ? "лично" : "всем";
    auto* item = new QListWidgetItem(time + "  " + sender + "  ·  " + target + "\n" +
                                     QString::fromUtf8(message.text));
    if (message.personal) item->setForeground(QColor("#6346ab"));

    // При одинаковом времени оба окна показывают сообщение хоста первым.
    qint64 key = message.time * 2 + (fromHost ? 0 : 1);
    item->setData(Qt::UserRole, key);
    int row = history.count();
    while (row > 0 && history.item(row - 1)->data(Qt::UserRole).toLongLong() > key) --row;
    history.insertItem(row, item);
    history.scrollToBottom();
}

int chat(int argc, char** argv, Conn& conn, Sync& sync, pid_t& child) {
    QApplication app(argc, argv);
    const bool host = child > 0;
    const int me = host ? 0 : 1;
    const int peer = 1 - me;
    QWidget window;
    window.setWindowTitle(host ? "Чат — хост" : "Чат — клиент");
    window.resize(480, 380);
    window.move(host ? 30 : 540, 40);
    QVBoxLayout layout(&window);
    QLabel status("Соединение установлено");
    QListWidget history;
    QCheckBox personal(host ? "Лично клиенту" : "Лично хосту");
    QLineEdit input;
    input.setPlaceholderText("Написать сообщение");
    QPushButton send("Отправить");
    layout.addWidget(&status);
    layout.addWidget(&history);
    layout.addWidget(&personal);
    layout.addWidget(&input);
    layout.addWidget(&send);

    QTimer timer;
    QElapsedTimer idle, pending;
    idle.start();
    auto disconnect = [&](const QString& reason) {
        timer.stop();
        status.setText(reason);
        send.setEnabled(false);
        input.setEnabled(false);
        if (host) stop_client(child, SIGKILL);
        else app.quit();
    };

    QObject::connect(&input, &QLineEdit::returnPressed, &send, &QPushButton::click);
    QObject::connect(&send, &QPushButton::clicked, [&] {
        QByteArray text = input.text().toUtf8();
        if (input.text().trimmed().isEmpty()) return;
        Message message{};
        if (text.size() >= static_cast<int>(sizeof(message.text))) {
            status.setText("Сообщение длиннее 2048 байт");
            return;
        }
        message.time = QDateTime::currentMSecsSinceEpoch();
        message.personal = personal.isChecked();
        std::memcpy(message.text, text.constData(), text.size());
        try {
            conn.write(message);
            notify(sync.ready[peer]);
            pending.start();
            send.setEnabled(false);
            status.setText("Ожидание доставки");
            append(history, message, host);
            input.clear();
        } catch (const std::exception& e) {
            disconnect(QString::fromUtf8(e.what()));
        }
    });

    QObject::connect(&timer, &QTimer::timeout, [&] {
        try {
            if (take(sync.ready[me])) {
                append(history, conn.read(), !host);
                notify(sync.received[peer]);
                if (host) idle.restart();
            }
            if (take(sync.received[me])) {
                pending.invalidate();
                send.setEnabled(true);
                status.setText("Доставлено");
            }
            if (pending.isValid() && pending.elapsed() >= 5000) {
                disconnect("Нет подтверждения за 5 секунд");
                return;
            }
            if (host) {
                pid_t result = waitpid(child, nullptr, WNOHANG);
                if (result == child) {
                    child = 0;
                    disconnect("Клиент вышел");
                } else if (result < 0 && errno != EINTR) {
                    child = 0;
                    disconnect("Ошибка waitpid");
                } else if (idle.elapsed() >= 60000) {
                    disconnect("Клиент не писал одну минуту");
                }
            }
        } catch (const std::exception& e) {
            disconnect(QString::fromUtf8(e.what()));
        }
    });
    timer.start(20);
    window.show();
#ifdef CHAT_TEST
    setupTest(window, host, child);
#endif
    return app.exec();
}
