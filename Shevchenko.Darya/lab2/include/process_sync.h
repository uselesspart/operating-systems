#pragma once
#include <semaphore.h>
#include <string>
#include <sys/types.h>

constexpr unsigned kSyncSlots = 8;
constexpr int kSyncTimeoutMs = 5000;

struct SharedSemaphores {
    sem_t resource_ready;
    sem_t client_ready;
    sem_t host_slots;
    sem_t client_slots;
};

class ProcessSync {
public:
    ProcessSync();
    ~ProcessSync();
    ProcessSync(const ProcessSync&) = delete;
    ProcessSync& operator=(const ProcessSync&) = delete;

    bool ok() const { return m_shared != nullptr && m_error.empty(); }
    const std::string& initError() const { return m_error; }

    static bool wait(sem_t* sem, int timeoutMs);
    static void post(sem_t* sem);

    bool waitResourceReady(int timeoutMs);
    void postResourceReady();

    bool waitClientReady(int timeoutMs);
    void postClientReady();

    bool acquireSlot(char sender, int timeoutMs);
    void releaseSlot(char sender);

private:
    SharedSemaphores* m_shared = nullptr;
    std::string m_error;
    pid_t m_ownerPid = 0;
};
