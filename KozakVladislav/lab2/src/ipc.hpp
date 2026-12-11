#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <semaphore.h>

using Clock = std::chrono::steady_clock;
inline constexpr auto syncTimeout = std::chrono::seconds(5);
inline constexpr std::size_t textLimit = 400;

enum class Sender : std::uint8_t { host, client };

struct Message {
    std::int64_t sentAt;  // CLOCK_MONOTONIC is shared by the two processes.
    std::int64_t wallTimeMs;
    std::uint16_t size;
    Sender sender;
    bool personal;
    char text[textLimit];
};

struct Direction {
    sem_t ready;
    sem_t consumed;
};

struct Shared {
    Direction toHost;
    Direction toClient;
    sem_t endpointsReady;
    sem_t clientOpened;
};

class SharedMemory {
public:
    SharedMemory();
    ~SharedMemory();
    SharedMemory(const SharedMemory&) = delete;
    SharedMemory& operator=(const SharedMemory&) = delete;

    Shared& get() const { return *data_; }
    void disown() { owner_ = false; }

private:
    Shared* data_;
    bool owner_ = true;
};

[[noreturn]] void systemError(const char* operation);
void post(sem_t& semaphore);
void waitFor(sem_t& semaphore);
bool takeIfReady(sem_t& semaphore);
void requireMessageSize(long bytes, const char* operation);

class Conn {
public:
    Conn();
    ~Conn();

    void open(bool host, Shared& shared);
    void close() noexcept;
    void read(Message& message);
    void write(const Message& message);

private:
    struct State;
    std::unique_ptr<State> state_;
};
