#pragma once
#include <cstddef>
#include <pthread.h>

class LazySet {
public:
    LazySet();
    ~LazySet();
    LazySet(const LazySet&) = delete;
    LazySet& operator=(const LazySet&) = delete;

    bool add(int item);
    bool remove(int item);
    bool contains(int item) const;

    std::size_t size_unsafe() const;

private:
    struct Node {
        int key;
        int kind;
        Node* next;
        int marked;
        Node* retired_next;
        pthread_mutex_t lock;

        Node(int k, int kd, Node* n);
        ~Node();
    };

    static bool less(const Node* n, int key);
    static bool equal(const Node* n, int key);
    static bool validate(const Node* pred, const Node* curr);
    void retire(Node* n);

    Node* head_;
    Node* retired_;
};
