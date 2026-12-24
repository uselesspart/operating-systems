#pragma once
#include <cstdint>
#include <string>
#include <sys/types.h>

// Оба процесса запущены из одной программы. Пакет помещается в одну запись FIFO.
struct Message {
    std::int64_t time;
    bool personal;
    char text[2049];
};

class Conn {
    int fd[2] = {-1, -1};
    std::string name[2];
    int side = 0;

public:
    Conn();
    ~Conn();
    Conn(const Conn&) = delete;
    Conn& operator=(const Conn&) = delete;

    void open(bool host);
    void write(const Message& message);
    Message read();
};
