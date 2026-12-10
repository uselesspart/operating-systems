#pragma once

#include "pthread_utils.hpp"
#include <memory>

class LockedStack {
public:
    LockedStack() = default;
    ~LockedStack() {
        while (head_) {
            Node* node = head_;
            head_ = node->next;
            delete node;
        }
    }
    LockedStack(const LockedStack&) = delete;
    LockedStack& operator=(const LockedStack&) = delete;
    void push(int value) {
        auto node = std::make_unique<Node>(Node{value, nullptr});
        Lock lock(mutex_);
        node->next = head_;
        head_ = node.release();
    }
    bool pop(int& value) {
        Node* node;
        {
            Lock lock(mutex_);
            if (!head_) return false;
            node = head_;
            value = node->value;
            head_ = node->next;
        }
        delete node;
        return true;
    }
    bool empty() const {
        Lock lock(mutex_);
        return head_ == nullptr;
    }
private:
    struct Node {
        int value;
        Node* next;
    };
    Node* head_ = nullptr;
    mutable Mutex mutex_;
};
