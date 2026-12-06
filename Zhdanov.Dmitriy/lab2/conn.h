#pragma once

#include <cstddef>
#include <string>

class Conn {
public:
    Conn(const std::string& id, bool create);
    ~Conn();

    Conn(const Conn&) = delete;
    Conn& operator=(const Conn&) = delete;

    bool accept();
    bool connect();
    bool read(void* buffer, std::size_t count);
    bool write(const void* buffer, std::size_t count);
    void stop();
    const std::string& error() const;

private:
    struct Impl;
    Impl* impl_;
};
