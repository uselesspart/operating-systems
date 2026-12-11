#include "runner.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <functional>
#include <numeric>
#include <pthread.h>
#include <sstream>

namespace {
using Clock = std::chrono::steady_clock;

class Gate {
    pthread_mutex_t mutex_{};
    pthread_cond_t condition_{};
    bool open_ = false;
public:
    Gate() {
        check(pthread_mutex_init(&mutex_, nullptr), "pthread_mutex_init");
        const int error = pthread_cond_init(&condition_, nullptr);
        if (error) { pthread_mutex_destroy(&mutex_); check(error, "pthread_cond_init"); }
    }
    ~Gate() { pthread_cond_destroy(&condition_); pthread_mutex_destroy(&mutex_); }
    void await() {
        check(pthread_mutex_lock(&mutex_), "pthread_mutex_lock");
        while (!open_) {
            const int error = pthread_cond_wait(&condition_, &mutex_);
            if (error) { pthread_mutex_unlock(&mutex_); check(error, "pthread_cond_wait"); }
        }
        check(pthread_mutex_unlock(&mutex_), "pthread_mutex_unlock");
    }
    void release() {
        check(pthread_mutex_lock(&mutex_), "pthread_mutex_lock");
        open_ = true;
        check(pthread_cond_broadcast(&condition_), "pthread_cond_broadcast");
        check(pthread_mutex_unlock(&mutex_), "pthread_mutex_unlock");
    }
};

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
void yieldReader() { check(pthread_yield(), "pthread_yield"); }
#pragma GCC diagnostic pop

struct Progress {
    bool cancelled = false;
    Clock::time_point deadline;

    void verify() const {
        if (__atomic_load_n(&cancelled, __ATOMIC_RELAXED))
            throw std::runtime_error("Worker cancelled");
        if (Clock::now() >= deadline) throw std::runtime_error("Scenario timeout");
    }
};

class Retry {
    Progress& progress_;
    Clock::time_point since_ = Clock::now();
public:
    explicit Retry(Progress& progress) : progress_(progress) {}
    void again() {
        progress_.verify();
        if (Clock::now() - since_ >= std::chrono::seconds(1)) yieldReader();
    }
    void success() { since_ = Clock::now(); }
};

struct Worker {
    Gate* gate;
    Progress* progress;
    Mutex* errorMutex;
    std::exception_ptr* error;
    std::function<void()> function;
    double milliseconds = 0;
};

void* entry(void* pointer) {
    auto& worker = *static_cast<Worker*>(pointer);
    try {
        worker.gate->await();
        worker.progress->verify();
        const auto start = Clock::now();
        worker.function();
        worker.milliseconds = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    } catch (...) {
        Lock lock(*worker.errorMutex);
        if (!*worker.error) *worker.error = std::current_exception();
        __atomic_store_n(&worker.progress->cancelled, true, __ATOMIC_RELAXED);
    }
    return nullptr;
}

std::vector<double> parallel(const std::vector<std::function<void()>>& functions, Progress& progress, int timeout) {
    Gate gate;
    Mutex errorMutex;
    std::exception_ptr error;
    std::vector<Worker> workers;
    workers.reserve(functions.size());
    for (const auto& function : functions) workers.push_back({&gate, &progress, &errorMutex, &error, function, 0});
    std::vector<pthread_t> threads(functions.size());
    std::size_t created = 0;
    int createError = 0;
    for (; created < threads.size(); ++created) {
        createError = pthread_create(&threads[created], nullptr, entry, &workers[created]);
        if (createError) {
            __atomic_store_n(&progress.cancelled, true, __ATOMIC_RELAXED);
            break;
        }
    }
    progress.deadline = Clock::now() + std::chrono::seconds(timeout);
    gate.release();
    for (std::size_t i = 0; i < created; ++i) check(pthread_join(threads[i], nullptr), "pthread_join");
    check(createError, "pthread_create");
    if (error) std::rethrow_exception(error);
    std::vector<double> times;
    for (const auto& worker : workers) times.push_back(worker.milliseconds);
    return times;
}

void verifySeen(const std::vector<unsigned>& seen) {
    for (unsigned count : seen) if (count != 1) throw std::runtime_error("Missing or repeated value");
}

void record(std::vector<unsigned>& seen, int value) {
    if (value < 0 || static_cast<std::size_t>(value) >= seen.size()) throw std::runtime_error("Value out of range");
    __atomic_fetch_add(&seen[static_cast<std::size_t>(value)], 1U, __ATOMIC_RELAXED);
}
}

Result runSet(FineSet& set, const std::vector<int>& data, int writers, int readers,
              Scenario scenario, int timeout, bool duplicateWriters) {
    if ((writers == 0 && readers == 0) || writers < 0 || readers < 0) throw std::invalid_argument("Invalid thread configuration");
    if (scenario == Scenario::Readers) for (int value : data) set.add(value);
    Progress progress;
    std::vector<unsigned> seen(data.size(), 0);
    std::vector<std::function<void()>> work;
    for (int id = 0; id < writers; ++id) {
        work.push_back([&, id] {
            const std::size_t step = duplicateWriters ? 1 : static_cast<std::size_t>(writers);
            for (std::size_t i = duplicateWriters ? 0 : id; i < data.size(); i += step) {
                progress.verify();
                const bool added = set.add(data[i]);
                if (!added && !duplicateWriters) throw std::runtime_error("Unexpected duplicate");
            }
        });
    }
    for (int id = 0; id < readers; ++id) {
        work.push_back([&, id] {
            Retry retry(progress);
            for (std::size_t i = id; i < data.size(); i += static_cast<std::size_t>(readers)) {
                progress.verify();
                while (!set.remove(data[i])) retry.again();
                retry.success();
                record(seen, data[i]);
            }
        });
    }
    Result result;
    result.milliseconds = parallel(work, progress, timeout);
    if (scenario == Scenario::Writers) {
        auto expected = data;
        std::sort(expected.begin(), expected.end());
        if (set.snapshot() != expected) throw std::runtime_error("Incorrect set contents");
        for (int value : data) if (!set.contains(value)) throw std::runtime_error("contains failed");
    } else {
        verifySeen(seen);
        if (!set.snapshot().empty()) throw std::runtime_error("Set is not empty");
    }
    return result;
}

Result runQueue(ScspQueue& queue, const std::vector<int>& data, Scenario scenario, int timeout) {
    if (scenario == Scenario::Readers)
        for (int value : data) if (!queue.enqueue(value)) throw std::runtime_error("Prefill capacity too small");
    Progress progress;
    std::vector<unsigned> seen(data.size(), 0);
    std::vector<std::function<void()>> work;
    Result result;
    result.consumed.reserve(data.size());
    if (scenario != Scenario::Readers) work.push_back([&] {
        Retry retry(progress);
        for (int value : data) {
            progress.verify();
            while (!queue.enqueue(value)) retry.again();
            retry.success();
        }
    });
    if (scenario != Scenario::Writers) work.push_back([&] {
        Retry retry(progress);
        for (std::size_t i = 0; i < data.size(); ++i) {
            progress.verify();
            int value;
            while (!queue.dequeue(value)) retry.again();
            retry.success();
            result.consumed.push_back(value);
            record(seen, value);
        }
    });
    result.milliseconds = parallel(work, progress, timeout);
    if (scenario == Scenario::Writers) {
        int value;
        while (queue.dequeue(value)) result.consumed.push_back(value);
    } else verifySeen(seen);
    if (result.consumed != data || !queue.empty()) throw std::runtime_error("FIFO order or queue contents violated");
    return result;
}

void testLookups(int timeout) {
    FineSet set;
    set.add(1000);
    Progress progress;
    std::vector<std::function<void()>> work;
    work.push_back([&] {
        for (int i = 0; i < 20000; ++i) {
            progress.verify();
            if (!set.add(i % 32) || !set.remove(i % 32)) throw std::runtime_error("Concurrent mutation failed");
        }
    });
    for (int id = 0; id < 2; ++id) {
        work.push_back([&, id] {
            for (int i = 0; i < 40000; ++i) {
                progress.verify();
                set.contains((i + id) % 32);
                if (!set.contains(1000)) throw std::runtime_error("Stable key disappeared during lookup");
            }
        });
    }
    parallel(work, progress, timeout);
    if (set.snapshot() != std::vector<int>{1000}) throw std::runtime_error("Concurrent lookup changed set");
}
