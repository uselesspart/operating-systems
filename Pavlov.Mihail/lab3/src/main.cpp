#include "benchmark.hpp"

#include <charconv>
#include <iostream>
#include <sched.h>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
int availableProcessors() {
    cpu_set_t allowed;
    if (sched_getaffinity(0, sizeof(allowed), &allowed) != 0) {
        throw std::runtime_error("cannot determine available processor count");
    }
    return CPU_COUNT(&allowed);
}

int positive(std::string_view text) {
    int result = 0;
    const char* end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end || result <= 0) {
        throw std::invalid_argument("expected a positive integer");
    }
    return result;
}

Options parseOptions(int argc, char** argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string_view key(argv[index]);
        if (++index == argc) throw std::invalid_argument("option requires a value");
        const std::string_view value(argv[index]);
        if (key == "--elements") options.elements = positive(value);
        else if (key == "--writers") options.writers = positive(value);
        else if (key == "--readers") options.readers = positive(value);
        else if (key == "--repeats") options.repeats = positive(value);
        else if (key == "--threads") {
            options.threads = value == "all" ? availableProcessors() : positive(value);
        } else {
            throw std::invalid_argument("unknown option: " + std::string(key));
        }
    }
    if (options.writers == 0 || options.writers > options.threads) options.writers = options.threads;
    if (options.readers == 0 || options.readers > options.threads) options.readers = options.threads;
    return options;
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "usage: parallel_sets [--elements N] [--threads N|all]"
                     " [--writers N] [--readers N] [--repeats N]\n";
        return 0;
    }
    try {
        const auto options = parseOptions(argc, argv);
        runBenchmarks(options);
        std::cout << "lab3 OK\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "lab3 FAILED: " << error.what() << '\n';
        return 1;
    }
}
