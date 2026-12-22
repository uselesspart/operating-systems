#pragma once

#include <iostream>
#include <stdexcept>

namespace test {

inline void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

inline void run_test(const char* name, void (*test_function)()) {
    test_function();
    std::cout << "[PASS] " << name << '\n';
}

}