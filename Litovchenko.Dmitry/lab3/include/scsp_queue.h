#pragma once
#include <cstddef>

#include "atomic_ops.h"

class ScspQueue {
public:
    ScspQueue() { head_ = tail_ = new Node(0); }

    ~ScspQueue() {
        while (head_) {
            Node* next = head_->next;
            delete head_;
            head_ = next;
        }
    }

    ScspQueue(const ScspQueue&) = delete;
    ScspQueue& operator=(const ScspQueue&) = delete;

    void enqueue(int val) {
        Node* n = new Node(val);
        store_rel(&tail_->next, n);
        tail_ = n;
    }

    bool dequeue(int& out) {
        Node* next = load_acq(&head_->next);
        if (!next) return false;
        out = next->val;
        Node* old = head_;
        head_ = next;
        delete old;
        return true;
    }

    bool empty() const { return load_acq(&head_->next) == nullptr; }

private:
    struct Node {
        int val;
        Node* next;
        explicit Node(int v) : val(v), next(nullptr) {}
    };

    alignas(64) Node* head_;
    alignas(64) Node* tail_;
};
