#include "workload.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

std::size_t thread_limit(int argc, char* argv[]) {
    const auto available = available_cpu_count();

    if (argc == 1) {
        return available;
    }

    if (argc != 2) {
        throw std::invalid_argument("Usage: test_concurrent [max_threads]");
    }

    const std::string argument = argv[1];
    std::size_t end = 0;
    const auto count = std::stoull(argument, &end);

    if (argument.empty() || argument[0] == '-' ||
        end != argument.size() || count == 0 || count > available) {
        throw std::invalid_argument("Invalid thread limit");
    }

    return static_cast<std::size_t>(count);
}

void run_case(ContainerType type, std::size_t writers,
              std::size_t readers, std::size_t items,
              std::size_t queue_capacity = 0) {
    const char* name = type == ContainerType::Queue ? "Queue" : "Stack";

    std::cout << name << ": writers=" << writers
              << ", readers=" << readers
              << ", items=" << items << std::flush;

    run_workload(type, writers, readers, items, queue_capacity);

    std::cout << " [PASS]\n";
}

}

int main(int argc, char* argv[]) {
    try {
        const auto limit = thread_limit(argc, argv);
        const auto items = std::max<std::size_t>(4096, limit);

        std::cout << "Thread limit: " << limit << '\n';

        run_case(ContainerType::Queue, 1, 0, items);
        run_case(ContainerType::Queue, 0, 1, items);

        for (std::size_t n = 1; n <= limit; ++n) {
            run_case(ContainerType::Stack, n, 0, items);
            run_case(ContainerType::Stack, 0, n, items);
        }

        if (limit >= 2) {
            run_case(ContainerType::Queue, 1, 1, items);
            run_case(ContainerType::Queue, 1, 1, 100000, 7);

            for (std::size_t writers = 1; writers < limit; ++writers) {
                for (std::size_t readers = 1; readers <= limit - writers;
                     ++readers) {
                    run_case(ContainerType::Stack, writers, readers, items);
                }
            }

            run_case(ContainerType::Stack, limit / 2, limit - limit / 2,
                     100000);
        }

        std::cout << "All concurrent tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << "\n[FAIL] " << error.what() << '\n';
        return 1;
    }

    return 0;
}