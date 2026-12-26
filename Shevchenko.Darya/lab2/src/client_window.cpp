#include "client_window.h"
#include "packet.h"

#include <QHBoxLayout>
#include <QListWidgetItem>
#include <QVBoxLayout>
#include <QWidget>
#include <cerrno>
#include <csignal>
#include <unistd.h>

ClientWindow::ClientWindow(IpcLink& link, pid_t hostPid, QWidget* parent)
    : QMainWindow(parent), m_link(link), m_hostPid(hostPid)
{
    setWindowTitle("Чат — Клиент");
    resize(700, 500);

    auto* central = new QWidget(this);
    auto* vbox = new QVBoxLayout(central);

    m_log = new QListWidget(central);
    vbox->addWidget(m_log);

    m_input = new QLineEdit(central);
    m_input->setPlaceholderText("Сообщение и Enter");
    vbox->addWidget(m_input);

    auto* row = new QHBoxLayout();
    m_toAll  = new QRadioButton("Всем",  central);
    m_toHost = new QRadioButton("Лично", central);
    m_toAll->setChecked(true);
    m_send = new QPushButton("Отправить", central);
    row->addWidget(m_toAll);
    row->addWidget(m_toHost);
    row->addStretch();
    row->addWidget(m_send);
    vbox->addLayout(row);

    m_status = new QLabel("Соединение с хостом установлено", central);
    vbox->addWidget(m_status);
    setCentralWidget(central);

    connect(m_send,  &QPushButton::clicked,     this, &ClientWindow::sendMessage);
    connect(m_input, &QLineEdit::returnPressed, this, &ClientWindow::sendMessage);

    m_pollTimer = new QTimer(this);
    connect(m_pollTimer, &QTimer::timeout, this, &ClientWindow::pollIncoming);
    m_pollTimer->start(50);

    m_hostTimer = new QTimer(this);
    connect(m_hostTimer, &QTimer::timeout, this, &ClientWindow::checkHost);
    m_hostTimer->start(1000);

    appendSystem("Вы подключились к чату");
}

ClientWindow::~ClientWindow() {
    m_pollTimer->stop();
    m_hostTimer->stop();
}

void ClientWindow::insertLog(qint64 ms, const QString& prefix, const QString& text, const QColor& color) {
    auto* item = new QListWidgetItem(prefix + text);
    item->setForeground(color);
    const qulonglong seq = m_nextSeq++;
    item->setData(Qt::UserRole, static_cast<qlonglong>(ms));
    item->setData(Qt::UserRole + 1, seq);

    int pos = m_log->count();
    while (pos > 0) {
        const QListWidgetItem* prev = m_log->item(pos - 1);
        const qint64 prevMs = prev->data(Qt::UserRole).toLongLong();
        const qulonglong prevSeq = prev->data(Qt::UserRole + 1).toULongLong();
        if (prevMs < ms || (prevMs == ms && prevSeq <= seq)) break;
        --pos;
    }
    m_log->insertItem(pos, item);
    m_log->scrollToBottom();
}

void ClientWindow::appendSystem(const QString& text) {
    insertLog(static_cast<qint64>(Packet::nowMs()), "[система] ", text, Qt::gray);
}

void ClientWindow::sendMessage() {
    if (m_stopped) return;
    const QString text = m_input->text();
    if (text.isEmpty()) return;

    Packet p;
    p.sender    = 'C';
    p.recipient = m_toAll->isChecked() ? 'A' : 'H';
    p.kind      = 'T';
    p.sentMs    = Packet::nowMs();
    p.text      = text.toStdString();

    if (m_link.writeLine(p.serialize()) != WriteStatus::Ok) {
        appendSystem("Ошибка отправки");
        return;
    }
    insertLog(static_cast<qint64>(p.sentMs), "[Вы] ", text, Qt::black);
    m_input->clear();
}

void ClientWindow::pollIncoming() {
    if (m_stopped) return;
    std::string line;
    for (;;) {
        auto st = m_link.readLine(line);
        if (st == ReadStatus::Nothing) break;
        if (st == ReadStatus::Closed) {
            stopCommunication("Хост закрыл соединение");
            break;
        }
        if (st == ReadStatus::Error) {
            stopCommunication("Ошибка чтения");
            break;
        }
        handleLine(line);
    }
}

void ClientWindow::handleLine(const std::string& line) {
    auto p = Packet::parse(line);
    if (!p) return;
    if (p->kind == 'B') {
        appendSystem("Хост попрощался");
        return;
    }
    const QString text = QString::fromStdString(p->text);
    const qint64 ts = p->sentMs > 0 ? static_cast<qint64>(p->sentMs)
                                    : static_cast<qint64>(Packet::nowMs());
    if (p->recipient == 'A')      insertLog(ts, "[Хост] ", text, Qt::black);
    else if (p->recipient == 'C') insertLog(ts, "[Хост→лично] ", text, Qt::darkBlue);
}

void ClientWindow::checkHost() {
    if (m_stopped) return;
    if (kill(m_hostPid, 0) < 0 && errno == ESRCH) {
        stopCommunication("Хост завершился");
    }
}

void ClientWindow::stopCommunication(const QString& reason) {
    if (m_stopped) return;
    m_stopped = true;
    m_pollTimer->stop();
    m_hostTimer->stop();
    appendSystem(reason);
}
