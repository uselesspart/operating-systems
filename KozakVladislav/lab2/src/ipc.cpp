#include "ipc.hpp"

#include <array>
#include <cerrno>
#include <new>
#include <sys/mman.h>
#include <system_error>

namespace {
auto semaphores(Shared& data) {
    return std::array{&data.toHost.ready, &data.toHost.consumed,
                      &data.toClient.ready, &data.toClient.consumed,
                      &data.endpointsReady, &data.clientOpened};
}
}

[[noreturn]] void systemError(const char* operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}

SharedMemory::SharedMemory() {
    void* memory = mmap(nullptr, sizeof(Shared), PROT_READ | PROT_WRITE,
                        MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (memory == MAP_FAILED) systemError("mmap");
    data_ = ::new (memory) Shared{};

    const auto all = semaphores(*data_);
    for (auto current = all.begin(); current != all.end(); ++current) {
        if (sem_init(*current, 1, 0) == 0) continue;
        const int error = errno;
        for (auto ready = all.begin(); ready != current; ++ready) sem_destroy(*ready);
        munmap(data_, sizeof(Shared));
        throw std::system_error(error, std::generic_category(), "sem_init");
    }
}

SharedMemory::~SharedMemory() {
    if (owner_) {
        for (auto* semaphore : semaphores(*data_)) sem_destroy(semaphore);
    }
    munmap(data_, sizeof(Shared));
}

void post(sem_t& semaphore) {
    if (sem_post(&semaphore) == -1) systemError("sem_post");
}

void waitFor(sem_t& semaphore) {
    timespec deadline{};
    if (clock_gettime(CLOCK_MONOTONIC, &deadline) == -1) systemError("clock_gettime");
    deadline.tv_sec += syncTimeout.count();
    while (sem_clockwait(&semaphore, CLOCK_MONOTONIC, &deadline) == -1) {
        if (errno != EINTR) systemError("sem_clockwait");
    }
}

bool takeIfReady(sem_t& semaphore) {
    while (sem_trywait(&semaphore) == -1) {
        if (errno == EAGAIN) return false;
        if (errno != EINTR) systemError("sem_trywait");
    }
    return true;
}

void requireMessageSize(long bytes, const char* operation) {
    if (bytes < 0) systemError(operation);
    if (static_cast<std::size_t>(bytes) != sizeof(Message)) {
        throw std::system_error(EPROTO, std::generic_category(), operation);
    }
}
