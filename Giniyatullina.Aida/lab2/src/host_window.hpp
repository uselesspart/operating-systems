#pragma once

#include <signal.h>
#include <sys/types.h>

#include <QWidget>

#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "rules.hpp"

class QCloseEvent;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTimer;

namespace lab2 {

class ClientWorker;
class OwnedPath;

class HostWindow : public QWidget {
 public:
    explicit HostWindow(const sigset_t& signalMask, QWidget* parent = nullptr);
    ~HostWindow() override;

    HostWindow(const HostWindow&) = delete;
    HostWindow& operator=(const HostWindow&) = delete;

 protected:
    void closeEvent(QCloseEvent* event) override;

 private:
    friend class ClientWorker;

    struct Event {
        enum class Type { joined, reply, failed, finished };

        Type type = Type::failed;
        int id = 0;
        int round = 0;
        int number = 0;
        Outcome outcome = Outcome::dead;
        std::string reason;
    };

    struct Client {
        pid_t pid = 0;
        bool ready = false;
        bool alive = true;
        int lastNumber = 0;
        Outcome lastOutcome = Outcome::dead;
        std::unique_ptr<ClientWorker> worker;
    };

    void pushEvent(Event event);
    void readSignals();
    void drainEvents();
    void registerClient(pid_t pid);
    void resendHandshake(int id);
    void prepareRound();
    void startRound(int wolf, bool automatic);
    void finishRound();
    void stopAll();
    void updateTable();
    void setInputEnabled(bool enabled);
    void logLine(const QString& message, bool error = false);

    int signalDescriptor_ = -1;
    QTimer* signalTimer_ = nullptr;
    QTimer* eventTimer_ = nullptr;
    QTimer* inputTimer_ = nullptr;
    QLabel* status_ = nullptr;
    QLabel* summary_ = nullptr;
    QPlainTextEdit* log_ = nullptr;
    QSpinBox* wolfInput_ = nullptr;
    QPushButton* throwButton_ = nullptr;
    QTableWidget* table_ = nullptr;

    std::unique_ptr<OwnedPath> directory_;
    std::map<int, Client> clients_;
    std::set<int> pending_;
    std::map<int, int> numbers_;
    std::map<int, Outcome> outcomes_;

    std::mutex queueMutex_;
    std::vector<Event> events_;

    std::mt19937 random_;
    int nextId_ = 1;
    int round_ = 0;
    int roundPlayers_ = 0;
    int lastWolf_ = 0;
    int allDeadRounds_ = 0;
    bool inputActive_ = false;
    bool roundRunning_ = false;
    bool finished_ = false;
    bool closing_ = false;
};

}  // namespace lab2