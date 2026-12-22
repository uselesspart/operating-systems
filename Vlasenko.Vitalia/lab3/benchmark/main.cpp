#include "benchmark.hpp"
#include "workload.hpp"

#include <charconv>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {

void print_usage() {
    std::cout << "Usage: lab3_benchmark [items] [runs] [writers readers]\n"
              << "Default: 100000 items, 5 measured runs\n"
              << "writers readers: optional extra stack configuration\n";
}

std::size_t parse_number(std::string_view text) {
    std::size_t value = 0;

    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), value);

    if (result.ec != std::errc{} ||
        result.ptr != text.data() + text.size()) {
        throw std::invalid_argument("Invalid numeric argument");
    }

    return value;
}

BenchmarkConfig parse_config(int argc, char* argv[]) {
    if (argc != 1 && argc != 2 && argc != 3 && argc != 5) {
        throw std::invalid_argument("Invalid number of arguments");
    }

    BenchmarkConfig config;

    if (argc >= 2) {
        config.items = parse_number(argv[1]);
    }

    if (argc >= 3) {
        config.runs = parse_number(argv[2]);
    }

    if (config.items == 0 ||
        config.items > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
        config.runs < 2) {
        throw std::invalid_argument("Items must be positive and runs at least 2");
    }

    if (argc == 5) {
        config.extra_stack = true;
        config.stack_writers = parse_number(argv[3]);
        config.stack_readers = parse_number(argv[4]);

        const auto limit = available_cpu_count();

        if ((config.stack_writers == 0 && config.stack_readers == 0) ||
            config.stack_writers > config.items ||
            config.stack_readers > config.items ||
            config.stack_writers > limit ||
            config.stack_readers > limit - config.stack_writers) {
            throw std::invalid_argument("Invalid stack thread configuration");
        }
    }

    return config;
}

}

int main(int argc, char* argv[]) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        print_usage();
        return 0;
    }

    try {
        run_benchmark(parse_config(argc, argv));
    } catch (const std::exception& error) {
        std::cerr << "[FAIL] " << error.what() << '\n';
        print_usage();
        return 1;
    }

    return 0;
}