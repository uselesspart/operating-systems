#include "host_window.h"
#include "packet.h"

#include <QHBoxLayout>
#include <QListWidgetItem>
#include <QVBoxLayout>
#include <QWidget>
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>

HostWindow::HostWindow(IpcLink& link, pid_t clientPid, QWidget* parent)
    : QMainWindow(parent), m_link(link), m_clientPid(clientPid)
{
    setWindowTitle("Чат — Хост");
    resize(700, 500);

    auto* central = new QWidget(this);
    auto* vbox = new QVBoxLayout(central);

    m_log = new QListWidget(central);
    vbox->addWidget(m_log);

    m_input = new QLineEdit(central);
    m_input->setPlaceholderText("Сообщение и Enter");
    vbox->addWidget(m_input);

    auto* row = new QHBoxLayout();
    m_toAll    = new QRadioButton("Всем",  central);
    m_toClient = new QRadioButton("Лично", central);
    m_toAll->setChecked(true);
    m_send = new QPushButton("Отправить", central);
    row->addWidget(m_toAll);
    row->addWidget(m_toClient);
    row->addStretch();
    row->addWidget(m_send);
    vbox->addLayout(row);

    m_status = new QLabel("Клиент подключён", central);
    vbox->addWidget(m_status);
    setCentralWidget(central);

    connect(m_send,  &QPushButton::clicked,     this, &HostWindow::sendMessage);
    connect(m_input, &QLineEdit::returnPressed, this, &HostWindow::sendMessage);

    m_pollTimer = new QTimer(this);
    connect(m_pollTimer, &QTimer::timeout, this, &HostWindow::pollIncoming);
    m_pollTimer->start(50);

    m_clientTimer = new QTimer(this);
    connect(m_clientTimer, &QTimer::timeout, this, &HostWindow::checkClient);
    m_clientTimer->start(1000);

    m_lastClientMsgMs = Packet::nowMs();
    appendSystem(QString("Клиент PID %1 присоединился").arg(m_clientPid));
}

HostWindow::~HostWindow() {
    m_pollTimer->stop();
    m_clientTimer->stop();
}

void HostWindow::insertLog(qint64 ms, const QString& prefix, const QString& text, const QColor& color) {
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

void HostWindow::appendSystem(const QString& text) {
    insertLog(static_cast<qint64>(Packet::nowMs()), "[система] ", text, Qt::gray);
}

void HostWindow::sendMessage() {
    if (m_stopped) return;
    const QString text = m_input->text();
    if (text.isEmpty()) return;

    Packet p;
    p.sender    = 'H';
    p.recipient = m_toAll->isChecked() ? 'A' : 'C';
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

void HostWindow::pollIncoming() {
    if (m_stopped) return;
    std::string line;
    for (;;) {
        auto st = m_link.readLine(line);
        if (st == ReadStatus::Nothing) break;
        if (st == ReadStatus::Closed) {
            stopCommunication("Клиент закрыл соединение");
            break;
        }
        if (st == ReadStatus::Error) {
            stopCommunication("Ошибка чтения");
            break;
        }
        handleLine(line);
    }
}

void HostWindow::handleLine(const std::string& line) {
    auto p = Packet::parse(line);
    if (!p) return;
    if (p->kind == 'B') {
        appendSystem("Клиент попрощался");
        return;
    }
    m_lastClientMsgMs = Packet::nowMs();
    const QString text = QString::fromStdString(p->text);
    const qint64 ts = p->sentMs > 0 ? static_cast<qint64>(p->sentMs)
                                    : static_cast<qint64>(Packet::nowMs());
    if (p->recipient == 'A')      insertLog(ts, "[Клиент] ", text, Qt::black);
    else if (p->recipient == 'H') insertLog(ts, "[Клиент→лично] ", text, Qt::darkBlue);
}

void HostWindow::checkClient() {
    if (m_stopped) return;
    int status = 0;
    pid_t r = waitpid(m_clientPid, &status, WNOHANG);
    if (r == m_clientPid) {
        stopCommunication("Клиент завершился");
        return;
    }
    if (Packet::nowMs() - m_lastClientMsgMs > 60000) {
        appendSystem("Клиент неактивен 60 с — SIGKILL");
        kill(m_clientPid, SIGKILL);
        stopCommunication("Клиент остановлен");
    }
}

void HostWindow::stopCommunication(const QString& reason) {
    if (m_stopped) return;
    m_stopped = true;
    m_pollTimer->stop();
    m_clientTimer->stop();
    appendSystem(reason);
}
