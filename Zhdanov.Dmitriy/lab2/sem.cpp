#include "sem.h"

#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>

Semaphore::Semaphore() : sem_(SEM_FAILED), owner_(false) {
}

Semaphore::~Semaphore() {
    close();
}

bool Semaphore::create(const std::string& name) {
    close();
    error_.clear();
    name_ = name;
    sem_unlink(name_.c_str());
    sem_ = sem_open(name_.c_str(), O_CREAT | O_EXCL, 0600, 1);
    if (sem_ == SEM_FAILED) {
        error_ = std::string("sem_open: ") + std::strerror(errno);
        return false;
    }
    owner_ = true;
    return true;
}

bool Semaphore::open(const std::string& name) {
    close();
    error_.clear();
    name_ = name;
    sem_ = sem_open(name_.c_str(), 0);
    if (sem_ == SEM_FAILED) {
        error_ = std::string("sem_open: ") + std::strerror(errno);
        return false;
    }
    owner_ = false;
    return true;
}

bool Semaphore::wait(int seconds) {
    error_.clear();
    if (sem_ == SEM_FAILED) {
        error_ = "семафор не открыт";
        return false;
    }

    struct timespec deadline {};
    if (clock_gettime(CLOCK_REALTIME, &deadline) != 0) {
        error_ = std::string("clock_gettime: ") + std::strerror(errno);
        return false;
    }
    deadline.tv_sec += seconds;

    while (true) {
        if (sem_timedwait(sem_, &deadline) == 0) {
            return true;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == ETIMEDOUT) {
            error_ = "тайм-аут ожидания семафора";
            return false;
        }
        error_ = std::string("sem_timedwait: ") + std::strerror(errno);
        return false;
    }
}

bool Semaphore::post() {
    error_.clear();
    if (sem_ == SEM_FAILED) {
        error_ = "семафор не открыт";
        return false;
    }
    if (sem_post(sem_) != 0) {
        error_ = std::string("sem_post: ") + std::strerror(errno);
        return false;
    }
    return true;
}

void Semaphore::close() {
    if (sem_ != SEM_FAILED) {
        sem_close(sem_);
        if (owner_) {
            sem_unlink(name_.c_str());
        }
    }
    sem_ = SEM_FAILED;
    owner_ = false;
    name_.clear();
}

const std::string& Semaphore::error() const {
    return error_;
}
