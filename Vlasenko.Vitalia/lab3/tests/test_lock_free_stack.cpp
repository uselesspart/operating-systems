#include "lock_free_stack.hpp"
#include "test_utils.hpp"

#include <iostream>
#include <limits>
#include <stdexcept>

namespace {

using test::check;
using test::run_test;

void test_empty_stack() {
    LockFreeStack stack(3);
    int value = 42;

    check(stack.empty(), "New stack must be empty");
    check(!stack.pop(value), "Pop from empty stack must fail");
    check(value == 42, "Failed pop must not modify output");
}

void test_lifo() {
    LockFreeStack stack(3);
    int value = 0;

    check(stack.push(10), "Cannot push 10");
    check(stack.push(20), "Cannot push 20");
    check(stack.push(30), "Cannot push 30");
    check(!stack.empty(), "Stack must not be empty");
    check(!stack.push(40), "Push limit must be enforced");

    check(stack.pop(value) && value == 30, "Expected 30");
    check(stack.pop(value) && value == 20, "Expected 20");
    check(stack.pop(value) && value == 10, "Expected 10");
    check(stack.empty(), "Stack must be empty after reading");
}

void test_interleaved_operations() {
    LockFreeStack stack(4);
    int value = 0;

    check(stack.push(1), "Cannot push 1");
    check(stack.push(2), "Cannot push 2");
    check(stack.pop(value) && value == 2, "Expected 2");
    check(stack.push(3), "Cannot push 3");
    check(stack.pop(value) && value == 3, "Expected 3");
    check(stack.push(4), "Cannot push 4");
    check(stack.pop(value) && value == 4, "Expected 4");
    check(stack.pop(value) && value == 1, "Expected 1");
    check(stack.empty(), "Stack must be empty");
}

void test_push_limit() {
    LockFreeStack stack(1);
    int value = 0;

    check(stack.push(-1), "Cannot push into new stack");
    check(!stack.push(2), "Push limit must be enforced");
    check(stack.pop(value) && value == -1, "Expected -1");
    check(!stack.push(2), "Popped node must not be reused");
    check(stack.empty(), "Exhausted stack must be empty");
}

void test_integer_values() {
    LockFreeStack stack(4);
    int value = 0;

    check(stack.push(std::numeric_limits<int>::min()), "Cannot push minimum");
    check(stack.push(0), "Cannot push zero");
    check(stack.push(0), "Cannot push duplicate");
    check(stack.push(std::numeric_limits<int>::max()), "Cannot push maximum");

    check(stack.pop(value) && value == std::numeric_limits<int>::max(),
          "Expected maximum");
    check(stack.pop(value) && value == 0, "Expected zero");
    check(stack.pop(value) && value == 0, "Expected duplicate zero");
    check(stack.pop(value) && value == std::numeric_limits<int>::min(),
          "Expected minimum");
    check(stack.empty(), "Stack must be empty");
}

void test_invalid_push_limit() {
    bool rejected = false;

    try {
        LockFreeStack stack(0);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }

    check(rejected, "Zero push limit must be rejected");
}

}

int main() {
    try {
        run_test("Empty stack", test_empty_stack);
        run_test("LIFO", test_lifo);
        run_test("Interleaved operations", test_interleaved_operations);
        run_test("Push limit", test_push_limit);
        run_test("Integer values", test_integer_values);
        run_test("Invalid push limit", test_invalid_push_limit);
    } catch (const std::exception& error) {
        std::cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }

    return 0;
}