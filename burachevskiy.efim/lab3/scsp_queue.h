#pragma once
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

class ScspQueue {
    std::vector<int> values_;
    alignas(64) std::size_t head_ = 0;
    alignas(64) std::size_t tail_ = 0;

    static std::size_t storageSize(std::size_t capacity) {
        if (!capacity || capacity == std::numeric_limits<std::size_t>::max())
            throw std::invalid_argument("Capacity must be positive and representable");
        return capacity + 1;
    }
    std::size_t next(std::size_t index) const { return (index + 1) % values_.size(); }

public:
    explicit ScspQueue(std::size_t capacity) : values_(storageSize(capacity)) {
        static_assert(__atomic_always_lock_free(sizeof(std::size_t), nullptr), "Native atomic indices required");
    }
    ScspQueue(const ScspQueue&) = delete;
    ScspQueue& operator=(const ScspQueue&) = delete;

    bool enqueue(int value) {
        const auto tail = __atomic_load_n(&tail_, __ATOMIC_RELAXED);
        const auto following = next(tail);
        if (following == __atomic_load_n(&head_, __ATOMIC_ACQUIRE)) return false;
        values_[tail] = value;
        __atomic_store_n(&tail_, following, __ATOMIC_RELEASE);
        return true;
    }
    bool dequeue(int& value) {
        const auto head = __atomic_load_n(&head_, __ATOMIC_RELAXED);
        if (head == __atomic_load_n(&tail_, __ATOMIC_ACQUIRE)) return false;
        value = values_[head];
        __atomic_store_n(&head_, next(head), __ATOMIC_RELEASE);
        return true;
    }
    bool empty() const {
        const auto head = __atomic_load_n(&head_, __ATOMIC_ACQUIRE);
        return head == __atomic_load_n(&tail_, __ATOMIC_ACQUIRE);
    }
};
