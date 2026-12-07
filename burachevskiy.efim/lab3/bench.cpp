#include "runner.h"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>

namespace {
const char* scenarioName(Scenario scenario) {
    switch (scenario) {
        case Scenario::Writers: return "write";
        case Scenario::Readers: return "read";
        case Scenario::Mixed: return "mixed";
    }
    return "";
}

template<class Run>
void measure(const char* type, const char* order, Scenario scenario, int writers, int readers,
             int repeats, Run run) {
    std::vector<double> totals;
    for (int repeat = 0; repeat < repeats; ++repeat) {
        const auto result = run();
        if (totals.empty()) totals.assign(result.milliseconds.size(), 0);
        for (std::size_t i = 0; i < totals.size(); ++i) totals[i] += result.milliseconds[i];
    }
    std::cout << std::left << std::setw(7) << type << std::setw(8) << order
              << std::setw(8) << scenarioName(scenario) << std::setw(4) << writers << std::setw(4) << readers;
    for (std::size_t i = 0; i < totals.size(); ++i) {
        if (i) std::cout << "; ";
        std::cout << (i < static_cast<std::size_t>(writers) ? "W" : "R")
                  << (i < static_cast<std::size_t>(writers) ? i + 1 : i - writers + 1)
                  << '=' << std::fixed << std::setprecision(3) << totals[i] / repeats;
    }
    std::cout << '\n';
}
}

void benchmark(const Options& options) {
    std::cout << "\nMean thread time (ms), repeats=" << options.repeats << '\n'
              << "Common comparable configurations: write 1+0, read 0+1, mixed 1+1.\n"
              << std::left << std::setw(7) << "Type" << std::setw(8) << "Order"
              << std::setw(8) << "Test" << std::setw(4) << "W" << std::setw(4) << "R"
              << "Thread times\n";
    for (bool shuffled : {false, true}) {
        std::vector<int> data(options.items);
        std::iota(data.begin(), data.end(), 0);
        if (shuffled) {
            std::mt19937 generator(options.seed);
            std::shuffle(data.begin(), data.end(), generator);
        }
        const char* order = shuffled ? "random" : "fixed";
        const auto setRow = [&](Scenario scenario, int writers, int readers) {
            measure("set", order, scenario, writers, readers, options.repeats, [&] {
                FineSet set;
                return runSet(set, data, writers, readers, scenario, options.timeout);
            });
        };
        for (int count = 1; count <= options.threads; ++count) {
            setRow(Scenario::Writers, count, 0);
            setRow(Scenario::Readers, 0, count);
        }
        for (int writers = 1; writers < options.threads; ++writers)
            for (int readers = 1; writers + readers <= options.threads; ++readers)
                setRow(Scenario::Mixed, writers, readers);
        for (auto scenario : {Scenario::Writers, Scenario::Readers, Scenario::Mixed}) {
            measure("queue", order, scenario, scenario == Scenario::Readers ? 0 : 1,
                    scenario == Scenario::Writers ? 0 : 1, options.repeats, [&] {
                ScspQueue queue(scenario == Scenario::Mixed ? options.capacity : options.items);
                return runQueue(queue, data, scenario, options.timeout);
            });
        }
    }
}
