#pragma once
#include "fine_set.h"
#include "scsp_queue.h"
#include <cstdint>
#include <string>
#include <vector>

struct Options {
    int items = 1000;
    int threads = 4;
    int repeats = 3;
    int capacity = 256;
    int timeout = 15;
    unsigned seed = 42;
    bool testsOnly = false;
};

struct Result {
    std::vector<double> milliseconds;
    std::vector<int> consumed;
};

enum class Scenario { Writers, Readers, Mixed };

Result runSet(FineSet& set, const std::vector<int>& data, int writers, int readers,
              Scenario scenario, int timeout, bool duplicateWriters = false);
Result runQueue(ScspQueue& queue, const std::vector<int>& data, Scenario scenario, int timeout);
void testStructures(const Options& options);
void benchmark(const Options& options);
void testLookups(int timeout);
