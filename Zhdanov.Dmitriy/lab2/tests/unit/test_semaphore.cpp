#include "check.hpp"
#include "sem.h"

#include <chrono>
#include <string>
#include <unistd.h>

int main() {
    std::string name = "/chat_test_" + std::to_string(getpid());

    Semaphore first;
    CHECK(first.create(name));
    CHECK(first.wait(1));

    auto start = std::chrono::steady_clock::now();
    CHECK(!first.wait(1));
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now() - start)
                       .count();
    CHECK(elapsed >= 900);

    CHECK(first.post());

    Semaphore second;
    CHECK(second.open(name));
    CHECK(second.wait(1));
    CHECK(second.post());

    first.close();
    second.close();

    Semaphore third;
    CHECK(!third.open(name));

    return finishTests();
}
