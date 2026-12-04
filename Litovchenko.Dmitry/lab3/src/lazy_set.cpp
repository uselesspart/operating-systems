#include "lazy_set.h"

#include "atomic_ops.h"

LazySet::Node::Node(int k, int kd, Node* n)
    : key(k), kind(kd), next(n), marked(0), retired_next(nullptr) {
    pthread_mutex_init(&lock, nullptr);
}

LazySet::Node::~Node() { pthread_mutex_destroy(&lock); }

LazySet::LazySet() : retired_(nullptr) {
    Node* tail = new Node(0, +1, nullptr);
    head_ = new Node(0, -1, tail);
}

LazySet::~LazySet() {
    Node* n = head_;
    while (n) {
        Node* next = n->next;
        delete n;
        n = next;
    }
    n = retired_;
    while (n) {
        Node* next = n->retired_next;
        delete n;
        n = next;
    }
}

bool LazySet::less(const Node* n, int key) {
    if (n->kind < 0) return true;
    if (n->kind > 0) return false;
    return n->key < key;
}

bool LazySet::equal(const Node* n, int key) { return n->kind == 0 && n->key == key; }

bool LazySet::validate(const Node* pred, const Node* curr) {
    return !load_acq(&pred->marked) && !load_acq(&curr->marked) && load_acq(&pred->next) == curr;
}

void LazySet::retire(Node* n) {
    Node* old = __atomic_load_n(&retired_, __ATOMIC_RELAXED);
    do {
        n->retired_next = old;
    } while (!__atomic_compare_exchange_n(&retired_, &old, n, false, __ATOMIC_RELEASE,
                                          __ATOMIC_RELAXED));
}

bool LazySet::add(int item) {
    for (;;) {
        Node* pred = head_;
        Node* curr = load_acq(&pred->next);
        while (less(curr, item)) {
            pred = curr;
            curr = load_acq(&curr->next);
        }

        pthread_mutex_lock(&pred->lock);
        pthread_mutex_lock(&curr->lock);
        bool valid = validate(pred, curr);
        bool added = false;
        if (valid && !equal(curr, item)) {
            Node* node = new Node(item, 0, curr);
            store_rel(&pred->next, node);
            added = true;
        }
        pthread_mutex_unlock(&curr->lock);
        pthread_mutex_unlock(&pred->lock);
        if (valid) return added;
    }
}

bool LazySet::remove(int item) {
    for (;;) {
        Node* pred = head_;
        Node* curr = load_acq(&pred->next);
        while (less(curr, item)) {
            pred = curr;
            curr = load_acq(&curr->next);
        }

        pthread_mutex_lock(&pred->lock);
        pthread_mutex_lock(&curr->lock);
        bool valid = validate(pred, curr);
        bool removed = false;
        if (valid && equal(curr, item)) {
            store_rel(&curr->marked, 1);
            store_rel(&pred->next, load_acq(&curr->next));
            retire(curr);
            removed = true;
        }
        pthread_mutex_unlock(&curr->lock);
        pthread_mutex_unlock(&pred->lock);
        if (valid) return removed;
    }
}

bool LazySet::contains(int item) const {
    const Node* curr = head_;
    while (less(curr, item)) curr = load_acq(&curr->next);
    return equal(curr, item) && !load_acq(&curr->marked);
}

std::size_t LazySet::size_unsafe() const {
    std::size_t n = 0;
    for (const Node* c = head_->next; c->kind == 0; c = c->next) ++n;
    return n;
}
