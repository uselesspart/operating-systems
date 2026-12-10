#pragma once

#include <chrono>
#include <pthread.h>
#include <stdexcept>
#include <string>
#include <cstring>

inline void checkPthread(int error, const char* operation) {
    if (error != 0) throw std::runtime_error(std::string(operation) + ": " + std::strerror(error));
}

class Mutex {
public:
    Mutex() { checkPthread(pthread_mutex_init(&value, nullptr), "pthread_mutex_init"); }
    ~Mutex() { pthread_mutex_destroy(&value); }
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;
    pthread_mutex_t value;
};

class Lock {
public:
    explicit Lock(Mutex& mutex) : mutex_(mutex) {
        checkPthread(pthread_mutex_lock(&mutex_.value), "pthread_mutex_lock");
    }
    ~Lock() { pthread_mutex_unlock(&mutex_.value); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
private:
    Mutex& mutex_;
};

inline void yieldReader() {
#if defined(__APPLE__)
    pthread_yield_np();
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    checkPthread(pthread_yield(), "pthread_yield");
#pragma GCC diagnostic pop
#endif
}

class StartGate {
public:
    StartGate() { checkPthread(pthread_cond_init(&condition_, nullptr), "pthread_cond_init"); }
    ~StartGate() { pthread_cond_destroy(&condition_); }
    bool wait() {
        Lock lock(mutex_);
        ++ready_;
        checkPthread(pthread_cond_broadcast(&condition_), "pthread_cond_broadcast");
        while (!open_) checkPthread(pthread_cond_wait(&condition_, &mutex_.value), "pthread_cond_wait");
        return !cancelled_;
    }
    void start(std::size_t count) {
        Lock lock(mutex_);
        while (ready_ < count) checkPthread(pthread_cond_wait(&condition_, &mutex_.value), "pthread_cond_wait");
        open_ = true;
        checkPthread(pthread_cond_broadcast(&condition_), "pthread_cond_broadcast");
    }
    void cancel() {
        Lock lock(mutex_);
        cancelled_ = true;
        open_ = true;
        checkPthread(pthread_cond_broadcast(&condition_), "pthread_cond_broadcast");
    }
private:
    Mutex mutex_;
    pthread_cond_t condition_{};
    std::size_t ready_ = 0;
    bool open_ = false;
    bool cancelled_ = false;
};
