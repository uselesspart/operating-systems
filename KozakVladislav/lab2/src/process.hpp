#pragma once

#include <optional>
#include <sys/types.h>

class ChildProcess {
public:
    explicit ChildProcess(pid_t pid) : pid_(pid) {}
    ~ChildProcess();
    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;

    std::optional<int> reap();
    void signal(int number) const;

private:
    pid_t pid_;
};
