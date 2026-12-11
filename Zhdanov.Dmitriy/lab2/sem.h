#pragma once

#include <semaphore.h>
#include <string>

class Semaphore {
public:
    Semaphore();
    ~Semaphore();

    Semaphore(const Semaphore&) = delete;
    Semaphore& operator=(const Semaphore&) = delete;

    bool create(const std::string& name);
    bool open(const std::string& name);
    bool wait(int seconds);
    bool post();
    void close();
    const std::string& error() const;

private:
    sem_t* sem_;
    bool owner_;
    std::string name_;
    std::string error_;
};
