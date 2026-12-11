#include "fine_set.h"

FineSet::Position::Position(Node* head, int key) : previous(head), current(nullptr) {
    previous->mutex.lock();
    try {
        current = previous->next;
        current->mutex.lock();
        while (current->key < key) {
            previous->mutex.unlock();
            previous = current;
            current = current->next;
            current->mutex.lock();
        }
    } catch (...) {
        previous->mutex.unlock();
        throw;
    }
}

FineSet::Position::~Position() {
    if (current) current->mutex.unlock();
    previous->mutex.unlock();
}

FineSet::~FineSet() {
    Node* node = head_.next;
    while (node != &tail_) {
        Node* next = node->next;
        delete node;
        node = next;
    }
}

bool FineSet::add(int key) {
    Position position(&head_, key);
    if (position.current->key == key) return false;
    position.previous->next = new Node(key, position.current);
    return true;
}

bool FineSet::remove(int key) {
    Position position(&head_, key);
    if (position.current->key != key) return false;
    Node* removed = position.current;
    position.previous->next = removed->next;
    removed->mutex.unlock();
    position.current = nullptr;
    delete removed;
    return true;
}

bool FineSet::contains(int key) {
    Position position(&head_, key);
    return position.current->key == key;
}

std::vector<int> FineSet::snapshot() {
    std::vector<int> result;
    head_.mutex.lock();
    Node* previous = &head_;
    Node* current = nullptr;
    try {
        current = previous->next;
        current->mutex.lock();
        while (current != &tail_) {
            result.push_back(static_cast<int>(current->key));
            previous->mutex.unlock();
            previous = current;
            current = current->next;
            current->mutex.lock();
        }
        current->mutex.unlock();
        previous->mutex.unlock();
    } catch (...) {
        if (current) current->mutex.unlock();
        previous->mutex.unlock();
        throw;
    }
    return result;
}
