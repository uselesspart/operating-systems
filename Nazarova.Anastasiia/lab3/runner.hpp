#pragma once

#include "pthread_utils.hpp"
#include <exception>
#include <functional>
#include <vector>

using Clock = std::chrono::steady_clock;

inline void runThreads(const std::vector<std::function<void()>>& functions, bool& cancelled) {
    StartGate gate;
    struct Task {
        StartGate* gate;
        const std::function<void()>* function;
        bool* cancelled;
        std::exception_ptr error;
    };
    std::vector<Task> tasks;
    tasks.reserve(functions.size());
    for (const auto& function : functions) tasks.push_back({&gate, &function, &cancelled, {}});
    std::vector<pthread_t> threads(functions.size());
    std::size_t created = 0;
    const auto execute = [](void* pointer) -> void* {
        auto& task = *static_cast<Task*>(pointer);
        try {
            if (task.gate->wait()) (*task.function)();
        } catch (...) {
            task.error = std::current_exception();
            __atomic_store_n(task.cancelled, true, __ATOMIC_SEQ_CST);
        }
        return nullptr;
    };
    try {
        for (; created < threads.size(); ++created) {
            checkPthread(pthread_create(&threads[created], nullptr, execute, &tasks[created]), "pthread_create");
        }
        gate.start(threads.size());
    } catch (...) {
        __atomic_store_n(&cancelled, true, __ATOMIC_SEQ_CST);
        gate.cancel();
        for (std::size_t i = 0; i < created; ++i) pthread_join(threads[i], nullptr);
        throw;
    }
    for (pthread_t thread : threads) checkPthread(pthread_join(thread, nullptr), "pthread_join");
    for (const auto& task : tasks) {
        if (task.error) std::rethrow_exception(task.error);
    }
}

inline void recordValue(std::vector<unsigned>& seen, int value) {
    if (value < 0 || static_cast<std::size_t>(value) >= seen.size()) {
        throw std::runtime_error("Прочитано значение вне исходного набора");
    }
    if (__atomic_fetch_add(&seen[static_cast<std::size_t>(value)], 1U, __ATOMIC_SEQ_CST) != 0) {
        throw std::runtime_error("Значение прочитано повторно");
    }
}

template<class Stack>
std::vector<double> runScenario(std::size_t items, std::size_t writers, std::size_t readers) {
    Stack stack;
    if (writers == 0) {
        for (std::size_t i = 0; i < items; ++i) stack.push(static_cast<int>(i));
    }
    std::vector<unsigned> seen(items, 0);
    std::vector<double> elapsed(writers + readers);
    std::vector<std::function<void()>> functions;
    bool cancelled = false;
    std::size_t finishedWriters = 0;
    for (std::size_t writer = 0; writer < writers; ++writer) {
        functions.emplace_back([&, writer] {
            const auto start = Clock::now();
            for (std::size_t value = writer; value < items; value += writers) {
                if (__atomic_load_n(&cancelled, __ATOMIC_SEQ_CST)) return;
                stack.push(static_cast<int>(value));
            }
            elapsed[writer] = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
            __atomic_add_fetch(&finishedWriters, std::size_t{1}, __ATOMIC_SEQ_CST);
        });
    }
    for (std::size_t reader = 0; reader < readers; ++reader) {
        functions.emplace_back([&, reader] {
            const auto start = Clock::now();
            const auto yieldInterval = std::chrono::seconds(1);
            auto nextYield = start + yieldInterval;
            const std::size_t quota = items / readers + (reader < items % readers);
            for (std::size_t read = 0; read < quota;) {
                if (__atomic_load_n(&cancelled, __ATOMIC_SEQ_CST)) return;
                int value;
                if (stack.pop(value)) {
                    recordValue(seen, value);
                    ++read;
                    nextYield = Clock::now() + yieldInterval;
                } else {
                    if (__atomic_load_n(&finishedWriters, __ATOMIC_SEQ_CST) == writers && stack.empty()) {
                        throw std::runtime_error("Стек опустел до завершения чтения");
                    }
                    if (Clock::now() >= nextYield) {
                        yieldReader();
                        nextYield = Clock::now() + yieldInterval;
                    }
                }
            }
            elapsed[writers + reader] = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        });
    }
    runThreads(functions, cancelled);
    if (readers == 0) {
        int value;
        while (stack.pop(value)) recordValue(seen, value);
    }
    if (!stack.empty()) throw std::runtime_error("После чтения стек не пуст");
    for (unsigned count : seen) {
        if (count != 1) throw std::runtime_error("Обнаружено потерянное значение");
    }
    return elapsed;
}
