#include "process_sync.h"

#include <cerrno>
#include <cstring>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

ProcessSync::ProcessSync() : m_ownerPid(getpid()) {
    void* mem = mmap(nullptr, sizeof(SharedSemaphores),
                     PROT_READ | PROT_WRITE,
                     MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) {
        m_error = std::string("mmap: ") + strerror(errno);
        return;
    }
    m_shared = static_cast<SharedSemaphores*>(mem);

    bool ok = true;
    ok = ok && (sem_init(&m_shared->resource_ready, 1, 0) == 0);
    ok = ok && (sem_init(&m_shared->client_ready, 1, 0) == 0);
    ok = ok && (sem_init(&m_shared->host_slots, 1, kSyncSlots) == 0);
    ok = ok && (sem_init(&m_shared->client_slots, 1, kSyncSlots) == 0);

    if (!ok) {
        m_error = std::string("sem_init: ") + strerror(errno);
        munmap(m_shared, sizeof(SharedSemaphores));
        m_shared = nullptr;
    }
}

ProcessSync::~ProcessSync() {
    if (!m_shared) return;
    if (getpid() == m_ownerPid) {
        sem_destroy(&m_shared->resource_ready);
        sem_destroy(&m_shared->client_ready);
        sem_destroy(&m_shared->host_slots);
        sem_destroy(&m_shared->client_slots);
    }
    munmap(m_shared, sizeof(SharedSemaphores));
    m_shared = nullptr;
}

bool ProcessSync::wait(sem_t* sem, int timeoutMs) {
    timespec ts{};
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += timeoutMs / 1000;
    ts.tv_nsec += (timeoutMs % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    for (;;) {
        if (sem_timedwait(sem, &ts) == 0) return true;
        if (errno == EINTR) continue;
        return false;
    }
}

void ProcessSync::post(sem_t* sem) {
    sem_post(sem);
}

bool ProcessSync::waitResourceReady(int timeoutMs) {
    return m_shared && wait(&m_shared->resource_ready, timeoutMs);
}

void ProcessSync::postResourceReady() {
    if (m_shared) post(&m_shared->resource_ready);
}

bool ProcessSync::waitClientReady(int timeoutMs) {
    return m_shared && wait(&m_shared->client_ready, timeoutMs);
}

void ProcessSync::postClientReady() {
    if (m_shared) post(&m_shared->client_ready);
}

bool ProcessSync::acquireSlot(char sender, int timeoutMs) {
    if (!m_shared) return false;
    sem_t* s = (sender == 'H') ? &m_shared->host_slots : &m_shared->client_slots;
    return wait(s, timeoutMs);
}

void ProcessSync::releaseSlot(char sender) {
    if (!m_shared) return;
    sem_t* s = (sender == 'H') ? &m_shared->host_slots : &m_shared->client_slots;
    post(s);
}
