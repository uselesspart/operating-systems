#pragma once

#include "checks.hpp"
#include "workers.hpp"

#include <chrono>
#include <ctime>
#include <vector>

struct Configuration {
    int writers;
    int readers;
};

template <typename Set>
class Trial {
public:
    Trial(Configuration config, const std::vector<int>& keys)
        : config_(config), keys_(keys), seen_(keys.size(), 0) {}

    std::vector<double> run() {
        if (config_.writers == 0) {
            for (auto it = keys_.rbegin(); it != keys_.rend(); ++it) {
                require(set_.add(*it), "cannot prefill set");
            }
        }

        auto times = runWorkers(config_.writers + config_.readers, [this](int id) {
            if (id < config_.writers) {
                // Readers must also stop waiting if insertion throws.
                try {
                    writeValues(id);
                } catch (...) {
                    markWriterDone();
                    throw;
                }
                markWriterDone();
            } else {
                readValues(id - config_.writers);
            }
        });
        verify();
        return times;
    }

private:
    Set set_;
    Configuration config_;
    const std::vector<int>& keys_;
    std::vector<unsigned> seen_;
    int writersFinished_ = 0;

    void markWriterDone() {
        __atomic_add_fetch(&writersFinished_, 1, __ATOMIC_RELEASE);
    }

    void writeValues(int id) {
        for (std::size_t index = id; index < keys_.size(); index += config_.writers) {
            require(set_.add(keys_[index]), "writer could not insert a unique key");
        }
    }

    void readValues(int id) {
        for (std::size_t index = id; index < keys_.size(); index += config_.readers) {
            const int key = keys_[index];
            removeWhenAvailable(key);
            __atomic_add_fetch(&seen_[key], 1, __ATOMIC_RELAXED);
        }
    }

    void removeWhenAvailable(int key) {
        using Clock = std::chrono::steady_clock;
        using namespace std::chrono_literals;
        auto deadline = Clock::now() + 1s;
        while (!set_.remove(key)) {
            if (__atomic_load_n(&writersFinished_, __ATOMIC_ACQUIRE) == config_.writers) {
                // A writer may have inserted the key after the first unsuccessful remove.
                require(set_.remove(key), "reader did not receive an expected key");
                return;
            }

            // Briefly pause between attempts to let writers acquire the list locks.
            const timespec pause {0, 50'000};
            nanosleep(&pause, nullptr);
            if (Clock::now() >= deadline) {
                yieldReader();
                deadline = Clock::now() + 1s;
            }
        }
    }

    void verify() {
        if (config_.readers == 0) {
            for (const int key : keys_) require(set_.contains(key), "missing key after writers test");
            for (const int key : keys_) require(set_.remove(key), "missing key during verification");
        } else {
            for (const auto count : seen_) require(count == 1, "key read zero or multiple times");
        }
        require(set_.empty(), "unexpected elements remain");
    }
};
