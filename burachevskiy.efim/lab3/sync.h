#pragma once
#include <pthread.h>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>

inline void check(int code, const char* operation) {
    if (code) throw std::runtime_error(std::string(operation) + ": " + std::strerror(code));
}

class Mutex {
    pthread_mutex_t value_{};
public:
    Mutex() { check(pthread_mutex_init(&value_, nullptr), "pthread_mutex_init"); }
    ~Mutex() { if (pthread_mutex_destroy(&value_)) std::abort(); }
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;
    void lock() { check(pthread_mutex_lock(&value_), "pthread_mutex_lock"); }
    void unlock() noexcept { if (pthread_mutex_unlock(&value_)) std::abort(); }
};

class Lock {
    Mutex& mutex_;
public:
    explicit Lock(Mutex& mutex) : mutex_(mutex) { mutex_.lock(); }
    ~Lock() { mutex_.unlock(); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
};
