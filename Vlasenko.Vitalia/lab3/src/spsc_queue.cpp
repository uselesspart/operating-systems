#include "spsc_queue.hpp"

#include <limits>
#include <stdexcept>

namespace {

static_assert(__atomic_always_lock_free(sizeof(std::size_t), nullptr),
              "Queue indices must support lock-free atomic operations");

std::size_t buffer_size(std::size_t capacity) {
    if (capacity == 0 ||
        capacity == std::numeric_limits<std::size_t>::max()) {
        throw std::invalid_argument("Invalid queue capacity");
    }

    return capacity + 1;
}

}

SpscQueue::SpscQueue(std::size_t capacity)
    : buffer_(buffer_size(capacity)) {
}

std::size_t SpscQueue::next_index(std::size_t index) const noexcept {
    return index + 1 == buffer_.size() ? 0 : index + 1;
}

bool SpscQueue::enqueue(int value) noexcept {
    const auto write_index =
        __atomic_load_n(&write_index_, __ATOMIC_RELAXED);

    const auto next = next_index(write_index);

    if (next == __atomic_load_n(&read_index_, __ATOMIC_ACQUIRE)) {
        return false;
    }

    buffer_[write_index] = value;

    // Публикуем индекс только после записи значения в буфер.
    __atomic_store_n(&write_index_, next, __ATOMIC_RELEASE);

    return true;
}

bool SpscQueue::dequeue(int& value) noexcept {
    const auto read_index =
        __atomic_load_n(&read_index_, __ATOMIC_RELAXED);

    if (read_index == __atomic_load_n(&write_index_, __ATOMIC_ACQUIRE)) {
        return false;
    }

    value = buffer_[read_index];

    // Разрешаем писателю повторно использовать ячейку после чтения.
    __atomic_store_n(&read_index_, next_index(read_index), __ATOMIC_RELEASE);

    return true;
}

bool SpscQueue::empty() const noexcept {
    const auto read_index =
        __atomic_load_n(&read_index_, __ATOMIC_RELAXED);

    const auto write_index =
        __atomic_load_n(&write_index_, __ATOMIC_ACQUIRE);

    return read_index == write_index;
}