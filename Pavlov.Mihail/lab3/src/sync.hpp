#pragma once

#include <cerrno>
#include <ctime>
#include <pthread.h>
#include <sched.h>
#include <system_error>
#include <utility>

inline void checkPthread(int error, const char* operation) {
    if (error != 0) throw std::system_error(error, std::generic_category(), operation);
}

inline void yieldReader() {
#if defined(__GLIBC__)
    // glibc exposes pthread_yield as the deprecated name of sched_yield.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    pthread_yield();
#pragma GCC diagnostic pop
#else
    sched_yield();
#endif
}

class Mutex {
public:
    Mutex() { checkPthread(pthread_mutex_init(&mutex_, nullptr), "pthread_mutex_init"); }
    ~Mutex() { pthread_mutex_destroy(&mutex_); }
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;

    void lock(bool reader) {
        if (!reader) {
            checkPthread(pthread_mutex_lock(&mutex_), "pthread_mutex_lock");
            return;
        }

        const int immediate = pthread_mutex_trylock(&mutex_);
        if (immediate != EBUSY) {
            checkPthread(immediate, "pthread_mutex_trylock");
            return;
        }
        for (;;) {
            timespec deadline {};
            if (clock_gettime(CLOCK_REALTIME, &deadline) != 0) {
                checkPthread(errno, "clock_gettime");
            }
            ++deadline.tv_sec;
            const int error = pthread_mutex_timedlock(&mutex_, &deadline);
            if (error != ETIMEDOUT) {
                checkPthread(error, "pthread_mutex_timedlock");
                return;
            }
            yieldReader();
        }
    }

    void unlock() { pthread_mutex_unlock(&mutex_); }
    pthread_mutex_t* native() { return &mutex_; }

private:
    pthread_mutex_t mutex_;
};

class Lock {
public:
    explicit Lock(Mutex* mutex, bool reader = false) : mutex_(mutex) {
        if (mutex_) mutex_->lock(reader);
    }

    ~Lock() { release(); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    Lock(Lock&& other) noexcept : mutex_(std::exchange(other.mutex_, nullptr)) {}

    Lock& operator=(Lock&& other) noexcept {
        release();
        mutex_ = std::exchange(other.mutex_, nullptr);
        return *this;
    }

    void release() {
        if (mutex_) mutex_->unlock();
        mutex_ = nullptr;
    }

private:
    Mutex* mutex_;
};


// Each worker must reach the gate before any thread starts its stopwatch.
// A failed pthread_create cancels the group and wakes threads already waiting.
class StartGate {
public:
    explicit StartGate(int count) : remaining_(count) {
        checkPthread(pthread_cond_init(&condition_, nullptr), "pthread_cond_init");
    }
    ~StartGate() { pthread_cond_destroy(&condition_); }

    bool wait() {
        Lock lock(&mutex_);
        if (--remaining_ == 0) wakeAll();
        while (remaining_ > 0 && !cancelled_) {
            checkPthread(pthread_cond_wait(&condition_, mutex_.native()), "pthread_cond_wait");
        }
        return !cancelled_;
    }

    void cancel() {
        Lock lock(&mutex_);
        cancelled_ = true;
        wakeAll();
    }

private:
    void wakeAll() {
        checkPthread(pthread_cond_broadcast(&condition_), "pthread_cond_broadcast");
    }

    Mutex mutex_;
    pthread_cond_t condition_;
    int remaining_;
    bool cancelled_ = false;
};
