#include "lock_free_stack.hpp"

#include <stdexcept>

LockFreeStack::LockFreeStack(std::size_t max_pushes)
    : nodes_(max_pushes) {
    static_assert(__atomic_always_lock_free(sizeof(Node*), nullptr),
                  "Stack head must support lock-free atomic operations");

    static_assert(__atomic_always_lock_free(sizeof(std::size_t), nullptr),
                  "Node index must support lock-free atomic operations");

    if (max_pushes == 0) {
        throw std::invalid_argument("Invalid stack push limit");
    }
}

LockFreeStack::Node* LockFreeStack::reserve_node() noexcept {
    auto index = __atomic_load_n(&next_node_, __ATOMIC_RELAXED);

    while (index < nodes_.size()) {
        // Каждый узел резервируется только один раз за время жизни стека.
        if (__atomic_compare_exchange_n(&next_node_, &index, index + 1,
                                        false, __ATOMIC_RELAXED,
                                        __ATOMIC_RELAXED)) {
            return &nodes_[index];
        }
    }

    return nullptr;
}

bool LockFreeStack::push(int value) noexcept {
    Node* node = reserve_node();

    if (node == nullptr) {
        return false;
    }

    node->value = value;

    Node* observed_head =
        __atomic_load_n(&head_, __ATOMIC_ACQUIRE);

    do {
        node->next = observed_head;
    } while (!__atomic_compare_exchange_n(
        &head_, &observed_head, node, false,
        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));

    return true;
}

bool LockFreeStack::pop(int& value) noexcept {
    Node* observed_head =
        __atomic_load_n(&head_, __ATOMIC_ACQUIRE);

    while (observed_head != nullptr) {
        Node* next = observed_head->next;

        if (__atomic_compare_exchange_n(
                &head_, &observed_head, next, false,
                __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            value = observed_head->value;

            // Узел остаётся в пуле: другие потоки могут хранить его адрес.
            return true;
        }
    }

    return false;
}

bool LockFreeStack::empty() const noexcept {
    return __atomic_load_n(&head_, __ATOMIC_ACQUIRE) == nullptr;
}