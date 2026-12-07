#pragma once
#include "sync.h"
#include <climits>
#include <vector>

class FineSet {
    struct Node {
        long long key;
        Node* next;
        Mutex mutex;
        Node(long long key, Node* next) : key(key), next(next) {}
    };
    Node tail_{LLONG_MAX, nullptr};
    Node head_{LLONG_MIN, &tail_};

    struct Position {
        Node* previous;
        Node* current;
        Position(Node* head, int key);
        ~Position();
        Position(const Position&) = delete;
        Position& operator=(const Position&) = delete;
    };

public:
    FineSet() = default;
    ~FineSet();
    FineSet(const FineSet&) = delete;
    FineSet& operator=(const FineSet&) = delete;
    bool add(int key);
    bool remove(int key);
    bool contains(int key);
    std::vector<int> snapshot();
};
