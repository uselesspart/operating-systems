#pragma once

#include <cstddef>
#include <vector>

class LockFreeStack {
public:
    explicit LockFreeStack(std::size_t max_pushes);

    LockFreeStack(const LockFreeStack&) = delete;
    LockFreeStack& operator=(const LockFreeStack&) = delete;

    bool push(int value) noexcept;
    bool pop(int& value) noexcept;
    bool empty() const noexcept;

private:
    struct Node {
        int value = 0;
        Node* next = nullptr;
    };

    Node* reserve_node() noexcept;

    std::vector<Node> nodes_;
    std::size_t next_node_ = 0;
    Node* head_ = nullptr;
};