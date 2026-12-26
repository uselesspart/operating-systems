#pragma once

#include "workers.hpp"

#include <limits>
#include <stdexcept>
#include <vector>

inline void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Set>
void testMethods() {
    Set set;
    const int first = std::numeric_limits<int>::min();
    const int last = std::numeric_limits<int>::max();
    require(set.empty(), "new set is not empty");
    require(set.add(last) && set.add(first) && set.add(0), "add failed");
    require(!set.add(first) && !set.add(0) && !set.add(last), "duplicate inserted");
    require(set.contains(first) && set.contains(0) && set.contains(last), "missing value");
    require(!set.contains(1) && !set.remove(1), "unexpected value in set");
    require(set.remove(0) && set.remove(first) && set.remove(last), "remove failed");
    require(!set.remove(0) && !set.contains(last) && set.empty(), "removed values remain");
}

// Unlike the timed trials, all workers contend for the same keys here.
template <typename Set>
void testContention(int threads) {
    Set set;
    constexpr int keys = 64;
    for (bool insert : {true, false}) {
        std::vector<unsigned> successes(keys, 0);
        runWorkers(threads, [&](int id) {
            for (int step = 0; step < keys; ++step) {
                const int key = id % 2 == 0 ? step : keys - 1 - step;
                const bool changed = insert ? set.add(key) : set.remove(key);
                if (changed) __atomic_add_fetch(&successes[key], 1, __ATOMIC_RELAXED);
            }
        });
        for (int key = 0; key < keys; ++key) {
            require(successes[key] == 1, "expected exactly one successful update per key");
            require(set.contains(key) == insert, "wrong state after competing updates");
        }
    }
    require(set.empty(), "unexpected key after concurrent removals");
}
