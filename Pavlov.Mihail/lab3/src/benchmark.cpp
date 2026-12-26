#include "benchmark.hpp"
#include "sets.hpp"
#include "trial.hpp"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <vector>

namespace {
    const char* scenario(Configuration config) {
        if (config.readers == 0) return "writers";
        if (config.writers == 0) return "readers";
        return "mixed";
    }

    void benchmark(const Options& options, Configuration config, bool shuffle) {
        const int threads = config.writers + config.readers;
        std::vector<double> coarse(threads);
        std::vector<double> optimistic(threads);

        std::vector<int> keys(options.elements);
        std::mt19937 generator(31073);

        for (int repeat = 0; repeat < options.repeats; ++repeat) {
            std::iota(keys.begin(), keys.end(), 0);
            if (shuffle) std::shuffle(keys.begin(), keys.end(), generator);

            const auto runCoarse = [&] { return Trial<CoarseSet>(config, keys).run(); };
            const auto runOptimistic = [&] { return Trial<OptimisticSet>(config, keys).run(); };

            std::vector<double> coarseRun;
            std::vector<double> optimisticRun;

            if (repeat % 2 == 0) {
                coarseRun = runCoarse();
                optimisticRun = runOptimistic();
            }
            else {
                optimisticRun = runOptimistic();
                coarseRun = runCoarse();
            }

            for (int i = 0; i < threads; ++i) {
                coarse[i] += coarseRun[i];
                optimistic[i] += optimisticRun[i];
            }
        }

        std::cout << std::left << std::setw(9) << (shuffle ? "random" : "fixed")
            << std::setw(10) << scenario(config) << std::setw(5) << "OK"
            << std::setw(5) << config.writers << config.readers << '\n';

        for (int i = 0; i < threads; ++i) {
            const auto name = i < config.writers ? "W" + std::to_string(i + 1) :
                "R" + std::to_string(i - config.writers + 1);

            std::cout << "    " << std::left << std::setw(15) << name
                << std::right << std::setw(13) << coarse[i] / options.repeats
                << std::setw(13) << optimistic[i] / options.repeats << '\n';
        }
    }
}

void runBenchmarks(const Options& options) {
    testMethods<CoarseSet>();
    testMethods<OptimisticSet>();

    const int contenders = std::min(options.threads, 4);
    testContention<CoarseSet>(contenders);
    testContention<OptimisticSet>(contenders);

    std::cout << "Set methods and competing updates OK\n";
    std::cout << "Data     Scenario  Test W    R\n"
        "    Thread           Coarse ms  Optimistic ms\n";
    std::cout << std::fixed << std::setprecision(4);

    for (const bool shuffle : {false, true}) {
        for (int writers = 1; writers <= options.writers; ++writers) {
            benchmark(options, { writers, 0 }, shuffle);
        }

        for (int readers = 1; readers <= options.readers; ++readers) {
            benchmark(options, { 0, readers }, shuffle);
        }

        for (int writers = 1; writers <= options.writers; ++writers) {
            const int readersMax = std::min(options.readers, options.threads - writers);
            for (int readers = 1; readers <= readersMax; ++readers) {
                benchmark(options, { writers, readers }, shuffle);
            }
        }
    }
}