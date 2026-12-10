#pragma once

#include "pthread_utils.hpp"
#include <cstddef>

class LockFreeStack {
public:
    LockFreeStack() { checkPthread(pthread_key_create(&key_, nullptr), "pthread_key_create"); }
    ~LockFreeStack() {
        pthread_key_delete(key_);
        while (head_) {
            Node* next = head_->next;
            delete head_;
            head_ = next;
        }
        while (records_) {
            Record* next = records_->next;
            while (records_->retired) {
                Node* node = records_->retired;
                records_->retired = node->retiredNext;
                delete node;
            }
            delete records_;
            records_ = next;
        }
    }
    LockFreeStack(const LockFreeStack&) = delete;
    LockFreeStack& operator=(const LockFreeStack&) = delete;
    void push(int value) {
        Node* node = new Node{value, nullptr, nullptr};
        node->next = __atomic_load_n(&head_, __ATOMIC_SEQ_CST);
        while (!__atomic_compare_exchange_n(&head_, &node->next, node, false,
                                            __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
    }
    bool pop(int& value) {
        Record& record = localRecord();
        Node* node = __atomic_load_n(&head_, __ATOMIC_SEQ_CST);
        while (node) {
            __atomic_store_n(&record.hazard, node, __ATOMIC_SEQ_CST);
            Node* current = __atomic_load_n(&head_, __ATOMIC_SEQ_CST);
            if (current != node) {
                node = current;
                continue;
            }
            Node* next = node->next;
            if (__atomic_compare_exchange_n(&head_, &node, next, false,
                                            __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
                value = node->value;
                __atomic_store_n(&record.hazard, static_cast<Node*>(nullptr), __ATOMIC_SEQ_CST);
                node->retiredNext = record.retired;
                record.retired = node;
                ++record.retiredCount;
                const auto count = __atomic_load_n(&recordCount_, __ATOMIC_SEQ_CST);
                if (record.retiredCount >= count + count) reclaim(record);
                return true;
            }
        }
        __atomic_store_n(&record.hazard, static_cast<Node*>(nullptr), __ATOMIC_SEQ_CST);
        return false;
    }
    bool empty() const { return __atomic_load_n(&head_, __ATOMIC_SEQ_CST) == nullptr; }
private:
    struct Node {
        int value;
        Node* next;
        Node* retiredNext;
    };
    struct Record {
        Node* hazard = nullptr;
        Node* retired = nullptr;
        std::size_t retiredCount = 0;
        Record* next = nullptr;
    };
    static_assert(__atomic_always_lock_free(sizeof(Node*), nullptr), "Нужен аппаратный CAS указателей");
    static_assert(__atomic_always_lock_free(sizeof(std::size_t), nullptr), "Нужен атомарный счётчик");

    Record& localRecord() {
        auto* record = static_cast<Record*>(pthread_getspecific(key_));
        if (record) return *record;
        record = new Record;
        const int error = pthread_setspecific(key_, record);
        if (error != 0) {
            delete record;
            checkPthread(error, "pthread_setspecific");
        }
        record->next = __atomic_load_n(&records_, __ATOMIC_SEQ_CST);
        while (!__atomic_compare_exchange_n(&records_, &record->next, record, false,
                                            __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
        __atomic_add_fetch(&recordCount_, std::size_t{1}, __ATOMIC_SEQ_CST);
        return *record;
    }
    bool protectedNode(Node* node) const {
        for (Record* record = __atomic_load_n(&records_, __ATOMIC_SEQ_CST); record; record = record->next) {
            if (__atomic_load_n(&record->hazard, __ATOMIC_SEQ_CST) == node) return true;
        }
        return false;
    }
    void reclaim(Record& record) {
        Node** link = &record.retired;
        while (*link) {
            Node* node = *link;
            if (protectedNode(node)) {
                link = &node->retiredNext;
            } else {
                *link = node->retiredNext;
                delete node;
                --record.retiredCount;
            }
        }
    }
    Node* head_ = nullptr;
    Record* records_ = nullptr;
    std::size_t recordCount_ = 0;
    pthread_key_t key_{};
};
