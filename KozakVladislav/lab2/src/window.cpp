#include "window.hpp"
#include "chat.hpp"
#include "process.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <iostream>
#include <sys/wait.h>

namespace {
QString senderName(Sender sender) {
    return sender == Sender::host ? QStringLiteral("Хост") : QStringLiteral("Клиент");
}

QString messageLine(const Message& message) {
    const auto time = QDateTime::fromMSecsSinceEpoch(message.wallTimeMs)
                          .toString(QStringLiteral("HH:mm:ss.zzz"));
    const auto receiver = message.sender == Sender::host ? Sender::client : Sender::host;
    const auto audience = message.personal
        ? QStringLiteral("лично → %1").arg(senderName(receiver))
        : QStringLiteral("всем");
    return QStringLiteral("%1  %2 · %3  |  %4")
        .arg(time, senderName(message.sender), audience,
             QString::fromUtf8(message.text, message.size));
}
}

int runWindow(int argc, char** argv, Conn& connection, Shared& shared,
              ChildProcess* child, const volatile std::sig_atomic_t& interrupted) {
    QApplication app(argc, argv);
    const bool host = child != nullptr;
    QWidget window;
    window.setWindowTitle(QStringLiteral("Локальный чат — %1 (%2)")
        .arg(senderName(host ? Sender::host : Sender::client),
             QStringLiteral(IPC_NAME)));
    window.resize(590, 370);
    if (const auto* screen = app.primaryScreen()) {
        const auto area = screen->availableGeometry();
        const int room = area.width() - 2 * window.width() - 30;
        if (room >= 0) {
            const int left = area.left() + room / 2;
            window.move(left + (host ? 0 : window.width() + 30),
                        area.top() + (area.height() - window.height()) / 2);
        }
    }

    auto* layout = new QVBoxLayout(&window);
    auto* status = new QLabel(host ? QStringLiteral("Клиент подключился")
                                   : QStringLiteral("Подключение к хосту установлено"));
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto* messages = new QListWidget;
    messages->setWordWrap(true);
    layout->addWidget(messages, 1);

    auto* row = new QHBoxLayout;
    auto* audience = new QComboBox;
    audience->addItem(QStringLiteral("Всем"));
    audience->addItem(host ? QStringLiteral("Лично клиенту") : QStringLiteral("Лично хосту"));
    row->addWidget(audience);
    auto* input = new QLineEdit;
    input->setPlaceholderText(QStringLiteral("Сообщение"));
    row->addWidget(input, 1);
    auto* send = new QPushButton(QStringLiteral("Отправить"));
    row->addWidget(send);
    layout->addLayout(row);

    window.show();
    input->setFocus();

    Chat chat(connection, shared, host);
    QTimer timer;
    timer.setInterval(15);
    bool connected = true;
    bool sessionError = false;
    auto report = [&](const QString& text) {
        status->setText(text);
        if (host) std::cerr << text.toStdString() << '\n';
    };
    auto disconnect = [&](const QString& reason, bool error) {
        connected = false;
        sessionError = error;
        input->setEnabled(false);
        audience->setEnabled(false);
        send->setEnabled(false);
        report(reason);
    };
    auto showMessage = [&](std::size_t index) {
        auto* item = new QListWidgetItem(messageLine(chat.history()[index]));
        messages->insertItem(static_cast<int>(index), item);
        messages->scrollToBottom();
    };
    auto submit = [&]() {
        if (!connected) return;
        const QByteArray text = input->text().trimmed().toUtf8();
        if (text.isEmpty()) return;
        if (static_cast<std::size_t>(text.size()) > textLimit) {
            status->setText(QStringLiteral("Слишком длинное сообщение (до %1 байт UTF-8)")
                            .arg(textLimit));
            return;
        }
        if (!chat.canSubmit()) {
            status->setText(QStringLiteral("Очередь сообщений заполнена"));
            return;
        }
        if (const auto index = chat.submit({text.constData(), static_cast<std::size_t>(text.size())},
                                           audience->currentIndex() == 1)) {
            showMessage(*index);
        }
        status->setText(host ? QStringLiteral("Клиент подключён")
                             : QStringLiteral("Подключение к хосту установлено"));
        input->clear();
        input->setFocus();
    };

    QObject::connect(send, &QPushButton::clicked, submit);
    QObject::connect(input, &QLineEdit::returnPressed, submit);
    QObject::connect(&timer, &QTimer::timeout, [&]() {
        if (interrupted) {
            app.quit();
            return;
        }
        try {
            if (child) {
                if (const auto exit = child->reap()) {
                    if (WIFSIGNALED(*exit)) {
                        std::cerr << "Клиент завершён сигналом " << WTERMSIG(*exit) << '\n';
                    }
                    if (connected) {
                        if (WIFEXITED(*exit) && WEXITSTATUS(*exit) == 0) {
                            disconnect(QStringLiteral("Клиент вышел из чата"), false);
                        } else {
                            disconnect(QStringLiteral("Клиент аварийно завершился"), true);
                        }
                    }
                    connection.close();
                }
            }
            if (!connected) return;

            if (const auto index = chat.tick()) showMessage(*index);
            if (child && chat.clientIsInactive()) {
                child->signal(SIGKILL);
                disconnect(QStringLiteral("Клиент не отправлял сообщения больше минуты. "
                                          "Отправлен SIGKILL"), false);
            }
        } catch (const std::exception& error) {
            disconnect(QString::fromUtf8(error.what()), true);
            if (child) {
                try {
                    child->signal(SIGKILL);
                } catch (const std::exception& stopError) {
                    std::cerr << stopError.what() << '\n';
                }
            } else {
                std::cerr << error.what() << '\n';
                app.exit(1);
            }
        }
    });

    if (host) std::cerr << "Клиент подключился\n";
    timer.start();
    app.exec();
    return sessionError ? 1 : 0;
}
