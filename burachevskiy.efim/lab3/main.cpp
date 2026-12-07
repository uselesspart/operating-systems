#include "runner.h"
#include <algorithm>
#include <iostream>
#include <limits>
#include <unistd.h>

namespace {
int number(const std::string& value, int minimum, int maximum) {
    if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
        throw std::invalid_argument("Expected a positive decimal integer");
    const auto parsed = std::stoull(value);
    if (parsed < static_cast<unsigned>(minimum) || parsed > static_cast<unsigned>(maximum))
        throw std::invalid_argument("Argument out of range");
    return static_cast<int>(parsed);
}
}

int main(int argc, char** argv) {
    try {
        Options options;
        const long processors = sysconf(_SC_NPROCESSORS_ONLN);
        const int hardware = processors > 0 ? static_cast<int>(processors) : 2;
        options.threads = std::max(2, std::min(hardware, 4));
        for (int i = 1; i < argc; ++i) {
            const std::string name = argv[i];
            if (name == "--help") {
                std::cout << "lab3 [--items N] [--threads N] [--repeats N] [--capacity N]\n"
                             "     [--seed N] [--timeout N] [--tests-only]\n";
                return 0;
            }
            if (name == "--tests-only") { options.testsOnly = true; continue; }
            if (++i == argc) throw std::invalid_argument("Option value missing");
            if (name == "--items") options.items = number(argv[i], 1, 100000);
            else if (name == "--threads") options.threads = number(argv[i], 2, 256);
            else if (name == "--repeats") options.repeats = number(argv[i], 1, 100);
            else if (name == "--capacity") options.capacity = number(argv[i], 1, 1000000);
            else if (name == "--timeout") options.timeout = number(argv[i], 1, 3600);
            else if (name == "--seed") options.seed = static_cast<unsigned>(number(argv[i], 0, std::numeric_limits<int>::max()));
            else throw std::invalid_argument("Unknown option: " + name);
        }
        std::cout << "Variant 10: fine-grained set + SCSP queue\n"
                  << "Items=" << options.items << ", thread budget=" << options.threads
                  << ", online CPUs=" << hardware << ", capacity=" << options.capacity
                  << ", seed=" << options.seed << '\n';
        testStructures(options);
        if (!options.testsOnly) benchmark(options);
        std::cout << "\nPASS all scenarios\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
