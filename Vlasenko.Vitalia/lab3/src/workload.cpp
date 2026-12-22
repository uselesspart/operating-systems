#include "workload.hpp"
#include "lock_free_stack.hpp"
#include "spsc_queue.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <pthread.h>
#include <sched.h>
#include <stdexcept>
#include <system_error>
#include <time.h>
#include <unistd.h>

namespace {

class QueueAdapter {
public:
    explicit QueueAdapter(std::size_t capacity)
        : queue_(capacity) {}

    bool push(int value) noexcept { return queue_.enqueue(value); }
    bool pop(int& value) noexcept { return queue_.dequeue(value); }
    bool empty() const noexcept { return queue_.empty(); }

private:
    SpscQueue queue_;
};

double now_ms() noexcept {
    timespec time{};

    if (clock_gettime(CLOCK_MONOTONIC, &time) != 0) {
        std::abort();
    }

    return static_cast<double>(time.tv_sec) * 1000.0 +
           static_cast<double>(time.tv_nsec) / 1000000.0;
}

void yield_waiting_thread() noexcept {
    // В задании требуется pthread_yield, хотя glibc рекомендует sched_yield.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    pthread_yield();
#pragma GCC diagnostic pop
}

template <typename Container>
struct SharedState {
    Container& container;
    std::vector<unsigned int> seen;
    bool started = false;
    bool failed = false;

    bool has_failed() const noexcept {
        return __atomic_load_n(&failed, __ATOMIC_RELAXED);
    }

    void fail() noexcept {
        __atomic_store_n(&failed, true, __ATOMIC_RELAXED);
    }

    void record(int value) noexcept {
        if (value < 0 || static_cast<std::size_t>(value) >= seen.size()) {
            fail();
            return;
        }

        if (__atomic_fetch_add(&seen[static_cast<std::size_t>(value)],
                               1u, __ATOMIC_RELAXED) != 0) {
            fail();
        }
    }
};

template <typename Container>
struct Worker {
    SharedState<Container>* shared;
    bool writer;
    std::size_t begin;
    std::size_t end;
    double duration_ms = 0.0;
};

template <typename Container>
void* worker_entry(void* argument) noexcept {
    auto& worker = *static_cast<Worker<Container>*>(argument);
    auto& shared = *worker.shared;

    while (!__atomic_load_n(&shared.started, __ATOMIC_ACQUIRE)) {
        sched_yield();
    }

    const double start = now_ms();

    for (std::size_t i = worker.begin;
         i < worker.end && !shared.has_failed(); ++i) {
        int value = static_cast<int>(i);
        double waiting_since = -1.0;

        while (!shared.has_failed()) {
            const bool success = worker.writer
                ? shared.container.push(value)
                : shared.container.pop(value);

            if (success) {
                if (!worker.writer) {
                    shared.record(value);
                }
                break;
            }

            // Ограничиваем ожидание, чтобы ошибки структуры не вешали тест.
            const double now = now_ms();

            if (waiting_since < 0.0) {
                waiting_since = now;
            } else if (now - waiting_since >= 10000.0) {
                shared.fail();
                break;
            } else if (now - waiting_since >= 1000.0) {
                yield_waiting_thread();
            }
        }
    }

    worker.duration_ms = now_ms() - start;

    return nullptr;
}

std::size_t range_begin(std::size_t index,
                        std::size_t workers,
                        std::size_t items) noexcept {
    return index * (items / workers) + std::min(index, items % workers);
}

void join_threads(const std::vector<pthread_t>& threads,
                  std::size_t created) noexcept {
    for (std::size_t i = 0; i < created; ++i) {
        if (pthread_join(threads[i], nullptr) != 0) {
            std::abort();
        }
    }
}

template <typename Container>
WorkloadResult execute(Container& container,
                       std::size_t writers,
                       std::size_t readers,
                       std::size_t items) {
    SharedState<Container> shared{
        container, std::vector<unsigned int>(items, 0)
    };

    if (writers == 0) {
        for (std::size_t i = 0; i < items; ++i) {
            if (!container.push(static_cast<int>(i))) {
                throw std::runtime_error("Cannot prefill container");
            }
        }
    }

    std::vector<Worker<Container>> workers;
    workers.reserve(writers + readers);

    for (std::size_t i = 0; i < writers; ++i) {
        workers.push_back({&shared, true,
            range_begin(i, writers, items),
            range_begin(i + 1, writers, items)});
    }

    for (std::size_t i = 0; i < readers; ++i) {
        workers.push_back({&shared, false,
            range_begin(i, readers, items),
            range_begin(i + 1, readers, items)});
    }

    std::vector<pthread_t> threads(workers.size());
    std::size_t created = 0;

    for (; created < threads.size(); ++created) {
        const int error = pthread_create(&threads[created], nullptr,
                                        worker_entry<Container>,
                                        &workers[created]);

        if (error != 0) {
            shared.fail();
            __atomic_store_n(&shared.started, true, __ATOMIC_RELEASE);
            join_threads(threads, created);

            throw std::system_error(error, std::generic_category(),
                                    "pthread_create");
        }
    }

    __atomic_store_n(&shared.started, true, __ATOMIC_RELEASE);
    join_threads(threads, created);

    if (shared.has_failed()) {
        throw std::runtime_error("Invalid value, duplicate or stalled worker");
    }

    if (readers == 0) {
        for (std::size_t i = 0; i < items; ++i) {
            int value = 0;

            if (!container.pop(value)) {
                throw std::runtime_error("Missing written value");
            }

            shared.record(value);
        }
    }

    if (shared.has_failed() || !container.empty() ||
        !std::all_of(shared.seen.begin(), shared.seen.end(),
                     [](unsigned int count) { return count == 1; })) {
        throw std::runtime_error("Incorrect final container contents");
    }

    WorkloadResult result;

    for (const auto& worker : workers) {
        if (worker.writer) {
            result.writer_times_ms.push_back(worker.duration_ms);
        } else {
            result.reader_times_ms.push_back(worker.duration_ms);
        }
    }

    return result;
}

}

std::size_t available_cpu_count() noexcept {
    cpu_set_t cpus;
    CPU_ZERO(&cpus);

    if (sched_getaffinity(0, sizeof(cpus), &cpus) == 0) {
        return static_cast<std::size_t>(CPU_COUNT(&cpus));
    }

    const long count = sysconf(_SC_NPROCESSORS_ONLN);
    return count > 0 ? static_cast<std::size_t>(count) : 1;
}

WorkloadResult run_workload(ContainerType type,
                            std::size_t writers,
                            std::size_t readers,
                            std::size_t items,
                            std::size_t queue_capacity) {
    if (items == 0 ||
        items > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
        (writers == 0 && readers == 0) ||
        writers > items || readers > items) {
        throw std::invalid_argument("Invalid workload configuration");
    }

    if (type == ContainerType::Queue) {
        if (writers > 1 || readers > 1) {
            throw std::invalid_argument("Queue supports one reader and writer");
        }

        if (queue_capacity == 0) {
            queue_capacity = items;
        }

        if ((writers == 0 || readers == 0) && queue_capacity < items) {
            throw std::invalid_argument("Queue capacity is too small");
        }

        QueueAdapter queue(queue_capacity);
        return execute(queue, writers, readers, items);
    }

    LockFreeStack stack(items);
    return execute(stack, writers, readers, items);
}