#include "spsc_queue.hpp"
#include "test_utils.hpp"

#include <initializer_list>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {

using test::check;
using test::run_test;

void test_empty_queue() {
    SpscQueue queue(3);
    int value = 42;

    check(queue.empty(), "New queue must be empty");
    check(!queue.dequeue(value), "Dequeue from empty queue must fail");
    check(value == 42, "Failed dequeue must not modify output");
}

void test_fifo_and_full_queue() {
    SpscQueue queue(3);
    int value = 0;

    check(queue.enqueue(10), "Cannot enqueue 10");
    check(queue.enqueue(20), "Cannot enqueue 20");
    check(queue.enqueue(30), "Cannot enqueue 30");
    check(!queue.empty(), "Queue must not be empty");
    check(!queue.enqueue(40), "Enqueue into full queue must fail");

    check(queue.dequeue(value) && value == 10, "Expected 10");
    check(queue.dequeue(value) && value == 20, "Expected 20");
    check(queue.dequeue(value) && value == 30, "Expected 30");
    check(queue.empty(), "Queue must be empty after reading");
}

void test_wrap_around() {
    SpscQueue queue(3);
    int value = 0;

    check(queue.enqueue(1), "Cannot enqueue 1");
    check(queue.enqueue(2), "Cannot enqueue 2");
    check(queue.dequeue(value) && value == 1, "Expected 1");
    check(queue.enqueue(3), "Cannot enqueue 3");
    check(queue.enqueue(4), "Cannot enqueue 4");

    check(queue.dequeue(value) && value == 2, "Expected 2");
    check(queue.dequeue(value) && value == 3, "Expected 3");
    check(queue.dequeue(value) && value == 4, "Expected 4");

    for (int i = 0; i < 1000; ++i) {
        check(queue.enqueue(i), "Enqueue failed after wrap-around");
        check(queue.dequeue(value) && value == i,
              "Incorrect value after wrap-around");
    }

    check(queue.empty(), "Queue must be empty after wrap-around");
}

void test_single_element_capacity() {
    SpscQueue queue(1);
    int value = 0;

    check(queue.enqueue(-1), "Cannot enqueue into single-slot queue");
    check(!queue.enqueue(2), "Single-slot queue must be full");
    check(queue.dequeue(value) && value == -1, "Expected -1");
    check(queue.enqueue(2), "Cannot reuse single-slot queue");
    check(queue.dequeue(value) && value == 2, "Expected 2");
}

void test_integer_values() {
    SpscQueue queue(4);
    int value = 0;

    const int values[] = {
        std::numeric_limits<int>::min(),
        0,
        0,
        std::numeric_limits<int>::max()
    };

    for (int expected : values) {
        check(queue.enqueue(expected), "Cannot enqueue integer value");
    }

    for (int expected : values) {
        check(queue.dequeue(value) && value == expected,
              "Incorrect integer value");
    }

    check(queue.empty(), "Queue must be empty");
}

void test_invalid_capacity() {
    for (std::size_t capacity :
         {std::size_t{0}, std::numeric_limits<std::size_t>::max()}) {
        bool rejected = false;

        try {
            SpscQueue queue(capacity);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }

        check(rejected, "Invalid capacity must be rejected");
    }
}

}

int main() {
    try {
        run_test("Empty queue", test_empty_queue);
        run_test("FIFO and full queue", test_fifo_and_full_queue);
        run_test("Wrap-around", test_wrap_around);
        run_test("Single-element capacity", test_single_element_capacity);
        run_test("Integer values", test_integer_values);
        run_test("Invalid capacity", test_invalid_capacity);
    } catch (const std::exception& error) {
        std::cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }

    return 0;
}