#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pthread.h>

inline void pthread_check(int error) {
    if (error) {
        std::fprintf(stderr, "pthread: %s\n", std::strerror(error));
        std::exit(1);
    }
}

class LockedStack {
    struct Node { int value; Node* next; };
    Node* head_ = nullptr;
    mutable pthread_mutex_t mutex_;

public:
    LockedStack() { pthread_check(pthread_mutex_init(&mutex_, nullptr)); }
    LockedStack(const LockedStack&) = delete;
    LockedStack& operator=(const LockedStack&) = delete;

    ~LockedStack() {
        while (head_) {
            Node* node = head_;
            head_ = node->next;
            delete node;
        }
        pthread_mutex_destroy(&mutex_);
    }

    void push(int value) {
        Node* node = new Node{value, nullptr};
        pthread_check(pthread_mutex_lock(&mutex_));
        node->next = head_;
        head_ = node;
        pthread_check(pthread_mutex_unlock(&mutex_));
    }

    bool pop(int& value) {
        pthread_check(pthread_mutex_lock(&mutex_));
        Node* node = head_;
        if (node) head_ = node->next;
        pthread_check(pthread_mutex_unlock(&mutex_));
        if (!node) return false;
        value = node->value;
        delete node;
        return true;
    }

    bool empty() const {
        pthread_check(pthread_mutex_lock(&mutex_));
        bool result = !head_;
        pthread_check(pthread_mutex_unlock(&mutex_));
        return result;
    }
};

class LockFreeStack {
    struct Node { int value; Node* next; Node* retired_next = nullptr; };
    struct Hazard { Node* node; Hazard* next; };
    static_assert(__atomic_always_lock_free(sizeof(Node*), nullptr));

    Node* head_ = nullptr;
    Node* retired_ = nullptr;
    Hazard* hazards_ = nullptr;

    // Слоты остаются до уничтожения стека и используются повторно.
    Hazard* protect(Node* node) {
        Hazard* first = __atomic_load_n(&hazards_, __ATOMIC_SEQ_CST);
        for (Hazard* slot = first; slot; slot = slot->next) {
            Node* empty = nullptr;
            if (__atomic_compare_exchange_n(&slot->node, &empty, node, false,
                                            __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
                return slot;
        }
        Hazard* slot = new Hazard{node, first};
        while (!__atomic_compare_exchange_n(&hazards_, &slot->next, slot, false,
                                             __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
        return slot;
    }

    bool protected_now(Node* node) const {
        Hazard* first = __atomic_load_n(&hazards_, __ATOMIC_SEQ_CST);
        for (Hazard* slot = first; slot; slot = slot->next)
            if (__atomic_load_n(&slot->node, __ATOMIC_SEQ_CST) == node) return true;
        return false;
    }

    void reclaim(Node* removed) {
        Node* pending = __atomic_exchange_n(&retired_, nullptr, __ATOMIC_SEQ_CST);
        if (removed) {
            removed->retired_next = pending;
            pending = removed;
        }
        while (pending) {
            Node* node = pending;
            pending = node->retired_next;
            if (!protected_now(node)) {
                delete node;
                continue;
            }
            // Другой читатель ещё может обращаться к node->next.
            node->retired_next = __atomic_load_n(&retired_, __ATOMIC_SEQ_CST);
            while (!__atomic_compare_exchange_n(&retired_, &node->retired_next, node, false,
                                                 __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
        }
    }

#ifdef STACK_TESTING
    friend struct LockFreeStackTest;
#endif

public:
    LockFreeStack() = default;
    LockFreeStack(const LockFreeStack&) = delete;
    LockFreeStack& operator=(const LockFreeStack&) = delete;

    ~LockFreeStack() {
        reclaim(nullptr);
        while (head_) {
            Node* node = head_;
            head_ = node->next;
            delete node;
        }
        while (hazards_) {
            Hazard* slot = hazards_;
            hazards_ = slot->next;
            delete slot;
        }
    }

    void push(int value) {
        Node* node = new Node{value, __atomic_load_n(&head_, __ATOMIC_SEQ_CST)};
        while (!__atomic_compare_exchange_n(&head_, &node->next, node, false,
                                             __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
    }

    bool pop(int& value) {
        for (;;) {
            Node* node = __atomic_load_n(&head_, __ATOMIC_SEQ_CST);
            if (!node) {
                reclaim(nullptr);
                return false;
            }
            Hazard* slot = protect(node);
            // Между чтением вершины и публикацией защиты узел могли снять.
            Node* expected = node;
            bool removed = node == __atomic_load_n(&head_, __ATOMIC_SEQ_CST) &&
                __atomic_compare_exchange_n(&head_, &expected, node->next, false,
                                            __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
            __atomic_store_n(&slot->node, nullptr, __ATOMIC_SEQ_CST);
            if (removed) {
                value = node->value;
                reclaim(node);
                return true;
            }
        }
    }

    bool empty() const { return __atomic_load_n(&head_, __ATOMIC_SEQ_CST) == nullptr; }
};
