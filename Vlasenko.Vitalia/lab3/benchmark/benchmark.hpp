#pragma once

#include <cstddef>

struct BenchmarkConfig {
    std::size_t items = 100000;
    std::size_t runs = 5;
    std::size_t stack_writers = 0;
    std::size_t stack_readers = 0;
    bool extra_stack = false;
};

void run_benchmark(const BenchmarkConfig& config);