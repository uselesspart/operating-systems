#pragma once

#include "sync.hpp"

#include <vector>

class CoarseSet {
public:
    CoarseSet() = default;
    CoarseSet(const CoarseSet&) = delete;
    CoarseSet& operator=(const CoarseSet&) = delete;

    ~CoarseSet() {
        while (head_) {
            Node* node = head_;
            head_ = node->next;
            delete node;
        }
    }

    bool add(int value) {
        Lock lock(&mutex_);
        Node*& link = linkTo(value);
        if (link && link->value == value) return false;
        link = new Node{ value, link };
        return true;
    }

    bool remove(int value) {
        Lock lock(&mutex_, true);
        Node*& link = linkTo(value);
        if (!link || link->value != value) return false;
        Node* removed = link;
        link = removed->next;
        delete removed;
        return true;
    }

    bool contains(int value) {
        Lock lock(&mutex_, true);
        const Node* node = linkTo(value);
        return node && node->value == value;
    }

    bool empty() {
        Lock lock(&mutex_, true);
        return head_ == nullptr;
    }

private:
    struct Node {
        int value;
        Node* next;
    };

    Node* head_ = nullptr;
    Mutex mutex_;

    Node*& linkTo(int value) {
        Node** link = &head_;
        while (*link && (*link)->value < value) link = &(*link)->next;
        return *link;
    }
};

class OptimisticSet {
public:
    OptimisticSet() {
        storeNext(&head_, &tail_);
        storeNext(&tail_, nullptr);
    }

    OptimisticSet(const OptimisticSet&) = delete;
    OptimisticSet& operator=(const OptimisticSet&) = delete;

    ~OptimisticSet() {
        for (Node* node : allocated_) delete node;
    }

    bool add(int value) {
        for (;;) {
            Node* pred = &head_;
            Node* curr = loadNext(pred);

            while (curr != &tail_ && curr->value < value) {
                pred = curr;
                curr = loadNext(curr);
            }

            Lock predLock(&pred->mutex);
            Lock currLock(&curr->mutex);

            if (!validate(pred, curr)) continue;
            if (curr != &tail_ && curr->value == value) return false;

            Node* node = new Node(value, curr);
            remember(node);
            storeNext(pred, node);
            return true;
        }
    }

    bool remove(int value) {
        for (;;) {
            Node* pred = &head_;
            Node* curr = loadNext(pred);

            while (curr != &tail_ && curr->value < value) {
                pred = curr;
                curr = loadNext(curr);
            }

            Lock predLock(&pred->mutex);
            Lock currLock(&curr->mutex);

            if (!validate(pred, curr)) continue;
            if (curr == &tail_ || curr->value != value) return false;

            storeNext(pred, loadNext(curr));
            return true;
        }
    }

    bool contains(int value) {
        Node* curr = loadNext(&head_);
        while (curr != &tail_ && curr->value < value) {
            curr = loadNext(curr);
        }
        return curr != &tail_ && curr->value == value;
    }

    bool empty() {
        Lock lock(&head_.mutex);
        return loadNext(&head_) == &tail_;
    }

private:
    struct Node {
        explicit Node(int value, Node* next = nullptr)
            : value(value), next(next) {}

        int value;
        Node* next;
        Mutex mutex;
    };

    Node head_{ 0 };
    Node tail_{ 0 };
    std::vector<Node*> allocated_;
    Mutex allocationMutex_;

    static Node* loadNext(Node* node) {
        return __atomic_load_n(&node->next, __ATOMIC_ACQUIRE);
    }

    static void storeNext(Node* node, Node* next) {
        __atomic_store_n(&node->next, next, __ATOMIC_RELEASE);
    }

    bool validate(Node* pred, Node* curr) {
        Node* node = &head_;
        while (node != pred && node != &tail_) {
            node = loadNext(node);
        }
        return node == pred && loadNext(pred) == curr;
    }

    void remember(Node* node) {
        try {
            Lock lock(&allocationMutex_);
            allocated_.push_back(node);
        }
        catch (...) {
            delete node;
            throw;
        }
    }
};