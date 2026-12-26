#pragma once

#include "sync.hpp"

#include <chrono>
#include <exception>
#include <vector>

// The argument array stays at a fixed address until the last pthread_join.
template <typename Task>
std::vector<double> runWorkers(int count, const Task& task) {
    struct Worker {
        StartGate& gate;
        const Task& task;
        int id;
        double milliseconds;
        std::exception_ptr error;
    };

    const auto execute = [](void* argument) noexcept -> void* {
        auto& worker = *static_cast<Worker*>(argument);
        using Clock = std::chrono::steady_clock;
        try {
            if (!worker.gate.wait()) return nullptr;
            const auto start = Clock::now();
            worker.task(worker.id);
            worker.milliseconds = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        } catch (...) {
            worker.error = std::current_exception();
        }
        return nullptr;
    };

    StartGate gate(count);
    std::vector<pthread_t> handles(count);
    std::vector<Worker> workers;
    workers.reserve(count);
    for (int id = 0; id < count; ++id) {
        workers.push_back({gate, task, id, 0.0, {}});
    }
    int started = 0;
    int error = 0;
    for (; started < count; ++started) {
        error = pthread_create(&handles[started], nullptr, execute, &workers[started]);
        if (error != 0) {
            gate.cancel();
            break;
        }
    }
    for (int i = 0; i < started; ++i) {
        checkPthread(pthread_join(handles[i], nullptr), "pthread_join");
    }
    checkPthread(error, "pthread_create");

    std::vector<double> times;
    times.reserve(count);
    for (const auto& worker : workers) {
        if (worker.error) std::rethrow_exception(worker.error);
        times.push_back(worker.milliseconds);
    }
    return times;
}
