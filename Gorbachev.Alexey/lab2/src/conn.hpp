#pragma once
#include <cstddef>
#include <string>
#include <semaphore.h>

class Conn {
public:
    Conn(int id, bool create);
    Conn(const Conn&) = delete;
    Conn& operator=(const Conn&) = delete;
    ~Conn();
    bool Read(void* buffer, std::size_t count);
    bool Write(const void* buffer, std::size_t count);
    static void SetHostPid(int pid);
private:
    int read_fd_{-1};
    int write_fd_{-1};
    bool owner_{false};
    sem_t* read_sem_{nullptr};
    sem_t* write_sem_{nullptr};
    std::string read_sem_name_;
    std::string write_sem_name_;
};
