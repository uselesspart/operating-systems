#pragma once

#include <memory>

#include "ipc.hpp"

namespace lab2 {

class Conn {
 public:
    Conn(const Session& session, bool create);
    ~Conn();

    Conn(const Conn&) = delete;
    Conn& operator=(const Conn&) = delete;

    void Connect(pid_t peer, Deadline deadline);
    void Read(void* buffer, std::size_t count, Deadline deadline);
    void Write(const void* buffer, std::size_t count, Deadline deadline);

 private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace lab2