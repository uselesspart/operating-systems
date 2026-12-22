#pragma once

#include <cstddef>
#include <vector>

class SpscQueue {
public:
    explicit SpscQueue(std::size_t capacity);

    SpscQueue(const SpscQueue&) = delete;
    SpscQueue& operator=(const SpscQueue&) = delete;

    bool enqueue(int value) noexcept;
    bool dequeue(int& value) noexcept;

    // Вызывается читателем либо после завершения всех потоков.
    bool empty() const noexcept;

private:
    std::size_t next_index(std::size_t index) const noexcept;

    std::vector<int> buffer_;
    std::size_t read_index_ = 0;
    std::size_t write_index_ = 0;
};