#include "conn.h"
#include "chat_logic.h"
#include <QApplication>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTextEdit>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QComboBox>
#include <QTimer>
#include <QDateTime>
#include <QStringList>  
#include <QTextCursor> 
#include <QByteArray>

#include <csignal>
#include <chrono>
#include <cstdio>
#include <thread>
#include <cstring>     
#include <atomic>     
#include <cerrno>     
#include <unistd.h>  
#include <pthread.h>  

static QTextEdit*  g_logView = nullptr;
static QTextEdit*  g_chatView = nullptr;
static QLabel*     g_status   = nullptr;
static QComboBox*  g_target   = nullptr;
static Conn*       g_conn     = nullptr;
static ChatLogic   g_logic;
static int         g_peerPid  = -1;

static sigset_t g_signalSet;

static std::atomic<bool> g_running{true};

static void logMsg(const QString& s) {
    if (g_logView) g_logView->append(
        QString("[%1] %2").arg(QDateTime::currentDateTime().toString("hh:mm:ss")).arg(s));
}

static int waitForClient() {
    while (g_running.load()) {
        siginfo_t info{};
        struct timespec timeout{};
        timeout.tv_sec = 1;
        timeout.tv_nsec = 0;

        int result = sigtimedwait(&g_signalSet,&info,&timeout);

        if (result == SIGUSR1 && info.si_pid > 0) return info.si_pid;
    
        if (result == -1 && errno != EAGAIN && errno != EINTR) {
            perror("sig timed wait");
            return -1;
        }
    }

    return -1;
}

static ChatMessage toChatMessage(const WireMessage& wm) {
    ChatMessage cm;
    cm.sender = wm.sender;
    cm.recipient = wm.type == WireMessage::PRIVATE ? wm.recipient : "";
    cm.content = wm.content;
    cm.timestamp = std::chrono::system_clock::time_point(std::chrono::duration_cast<std::chrono::system_clock::duration>(std::chrono::milliseconds(wm.timestamp_ms)));
    return cm;
}

// Отображение отсортированной истории сообщений.
static void refreshChat() {
    QStringList lines;

    for (const auto& msg : g_logic.messages()) {
        auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(msg.timestamp.time_since_epoch()).count();
        // Преобразуем время в формат Qt.
        QString time = QDateTime::fromMSecsSinceEpoch(milliseconds).toString("hh:mm:ss.zzz");

        if (msg.recipient.empty()) {
            lines.append(QString("[%1] [All] %2: %3").arg(time).arg(QString::fromStdString(msg.sender)).arg(QString::fromStdString(msg.content)));
        } else {
            lines.append(QString("[%1] [Private] %2 -> %3: %4").arg(time).arg(QString::fromStdString(msg.sender)).arg(QString::fromStdString(msg.recipient)).arg(QString::fromStdString(msg.content)));
        }
    }

    g_chatView->setPlainText(lines.join("\n"));
    g_chatView->moveCursor(QTextCursor::End);
}

static void disconnectClient(const QString& reason) {

    logMsg(reason);
    if (g_peerPid > 0) {
        kill(g_peerPid, SIGTERM);
    }

    delete g_conn;
    g_conn = nullptr;
    g_peerPid = -1;
    g_logic.removeParticipant("client");
    g_status->setText("Client disconnected");
    g_target->clear();
    g_target->addItem("All", QString(""));
}

static void processIncoming() {

    if (!g_conn) return;
    WireMessage wm{};

    if (!g_conn->Read(&wm, sizeof(wm))) {
        if (g_conn->HasFailed()) {
            disconnectClient("Connection read failed");
        }
        return;
    }

    // Служебные подтверждения не отображаем
    if (wm.type == WireMessage::ACK) return;

    if (wm.type != WireMessage::BROADCAST && wm.type != WireMessage::PRIVATE) {

        logMsg("Unknown message type");
        return;
    }

    wm.sender[sizeof(wm.sender) - 1] = '\0';
    wm.recipient[sizeof(wm.recipient) - 1] = '\0';
    wm.content[sizeof(wm.content) - 1] = '\0';

    std::string sender(wm.sender);

    if (sender != "client") {
        logMsg("Unknown sender");
        return;
    }

    if (wm.type == WireMessage::PRIVATE &&
        std::string(wm.recipient) != "host") {

        logMsg("Unknown recipient");
        return;
    }

    if (wm.type == WireMessage::BROADCAST) {
        wm.recipient[0] = '\0';
    }

    g_logic.addParticipant(sender);
    g_logic.updateActivity(sender, std::chrono::system_clock::now());
    ChatMessage cm = toChatMessage(wm);
    auto targets = g_logic.routeMessage(cm);

    for (const auto& t : targets) {
        if (t == "host") {
            g_logic.addMessage(cm);
            refreshChat();
        }
    }

    WireMessage ack = wm;
    ack.type = WireMessage::ACK;

    if (!g_conn->Write(&ack, sizeof(ack))) {
        disconnectClient("ACK write failed");
        return;
    }

    logMsg("Message received");
}

int main(int argc, char* argv[]) {
    sigemptyset(&g_signalSet);
    sigaddset(&g_signalSet, SIGUSR1);
    if (pthread_sigmask(
            SIG_BLOCK,
            &g_signalSet,
            nullptr
        ) != 0) {

        fprintf(stderr, "Failed to block SIGUSR1\n");
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);
    QApplication app(argc, argv);

    QWidget window;
    window.setWindowTitle("Chat Host - Client");
    window.resize(700, 500);

    g_status   = new QLabel("Waiting for client...", &window);
    g_chatView = new QTextEdit(&window);  g_chatView->setReadOnly(true);
    g_logView  = new QTextEdit(&window);  g_logView->setReadOnly(true);
    g_logView->setMaximumHeight(100);

    QLineEdit*  input  = new QLineEdit(&window);
    QPushButton* sendBtn = new QPushButton("Send", &window);
    g_target = new QComboBox(&window);
    g_target->addItem("All", QString(""));

    QHBoxLayout* inputLayout = new QHBoxLayout;
    inputLayout->addWidget(g_target);
    inputLayout->addWidget(input);
    inputLayout->addWidget(sendBtn);

    QVBoxLayout* main = new QVBoxLayout(&window);
    main->addWidget(g_status);
    main->addWidget(g_chatView, 3);
    main->addWidget(g_logView, 1);
    main->addLayout(inputLayout);

    QObject::connect(sendBtn, &QPushButton::clicked, [&]() {
        if (!g_conn) {
            logMsg("No connected client");
            return;
        }

        QString text = input->text().trimmed();
        if (text.isEmpty()) return;

        WireMessage wm;
        wm.type = g_target->currentData().toString().isEmpty()? WireMessage::BROADCAST : WireMessage::PRIVATE;
        
        QByteArray content = text.toUtf8();
        if (static_cast<size_t>(content.size()) >= sizeof(wm.content)) {
            logMsg("Message is too long");
            return;
        }

        strncpy(wm.sender, "host", sizeof(wm.sender)-1);
        strncpy(wm.recipient, g_target->currentData().toString().toUtf8().constData(), sizeof(wm.recipient)-1);
        strncpy(wm.content, content.constData(), sizeof(wm.content)-1);
        wm.timestamp_ms = QDateTime::currentMSecsSinceEpoch();

        if (!g_conn->Write(&wm, sizeof(wm))) { 
            disconnectClient("Connection write failed");
            return; 
        }
        
        g_logic.addMessage(toChatMessage(wm));
        refreshChat();
        input->clear();
        logMsg("Message sent");
    });

    QTimer readTimer;
    QObject::connect(&readTimer, &QTimer::timeout, processIncoming);
    readTimer.start(100);

    QTimer timeoutTimer;
    QObject::connect(&timeoutTimer, &QTimer::timeout, [&]() {
        if (!g_conn) return;
        if (g_peerPid > 0 && kill(g_peerPid, 0) == -1 && errno == ESRCH) {
            g_peerPid = -1;
            disconnectClient("Client process terminated");
            return;
        }
        auto now = std::chrono::system_clock::now();
        auto timedOut = g_logic.getTimedOutParticipants(now);

        for (const auto& name : timedOut) {
            if (name != "client") continue;
            logMsg(QString("Timeout: %1 - SIGKILL").arg(QString::fromStdString(name)));

            if (g_peerPid > 0) {
                if (kill(g_peerPid, SIGKILL) == -1) {
                    perror("kill SIGKILL");
                    logMsg("Failed to send SIGKILL");
                } else {
                    logMsg("SIGKILL sent to client");
                }
            }
            
            g_peerPid = -1;
            disconnectClient("Client inactivity timeout");
            break;
        }
    });
    
    timeoutTimer.start(1000);

    QTimer targetUpdateTimer;
    QObject::connect(&targetUpdateTimer, &QTimer::timeout, [&]() {
        if (!g_conn) return;
        QString currentText = g_target->currentText();
        g_target->blockSignals(true);
        g_target->clear();
        g_target->addItem("All", QString(""));
        for (const auto& p : g_logic.participants()){
            if (p != "host") g_target->addItem(QString::fromStdString(p), QString::fromStdString(p));
        }
        int index = g_target->findText(currentText);
        if (index != -1) g_target->setCurrentIndex(index);
        g_target->blockSignals(false);
    });
    targetUpdateTimer.start(1000);

    window.show();

    Conn *pendingConn = createConn("", true);
    if (!pendingConn || pendingConn->HasFailed())
    {
        delete pendingConn;
        fprintf(stderr, "Failed to create connection\n");
        return 1;
    }

    printf("Host PID: %d\n", static_cast<int>(getpid()));
    fflush(stdout);
    std::thread handshakeThread([&](){
    int clientPid = waitForClient();
    if (clientPid <= 0) return;

    QMetaObject::invokeMethod(&window, [clientPid]() {
            logMsg(QString("SIGUSR1 received from PID %1").arg(clientPid));
        },Qt::QueuedConnection);

    if (!pendingConn->Handshake()) {
        QMetaObject::invokeMethod(&window,[]() {
                logMsg("Handshake failed");
                g_status->setText("Handshake failed");
            },Qt::QueuedConnection);

        kill(clientPid, SIGTERM);

        return;
    }

    int socketPid = pendingConn->GetPeerPid();

    if (socketPid > 0 && socketPid != clientPid) {
        QMetaObject::invokeMethod(&window,[]() {
                logMsg("Client PID mismatch");
            },Qt::QueuedConnection);
        return;
    }

    QMetaObject::invokeMethod(&window,[&, clientPid]() {
            g_conn = pendingConn;
            pendingConn = nullptr;
            g_peerPid = clientPid;

            g_logic.addParticipant("host");
            g_logic.addParticipant("client");
            g_status->setText("Client connected");

            logMsg("Client joined");
        },Qt::QueuedConnection); 
    });

    int rc = app.exec();
    g_running.store(false);

    if (handshakeThread.joinable())
    {
        handshakeThread.join();
    }

    if (g_peerPid > 0)
    {
        kill(g_peerPid, SIGTERM);
    }

    delete g_conn;
    delete pendingConn;
    return rc;
}