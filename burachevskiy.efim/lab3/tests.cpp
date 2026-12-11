#include "runner.h"

#include <algorithm>
#include <climits>
#include <iostream>
#include <numeric>
#include <random>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

void testStructures(const Options& options) {
    testLookups(options.timeout);
    std::cout << "PASS concurrent contains/add/remove\n";
    {
        FineSet set;
        for (int value : {INT_MIN, -1, 0, INT_MAX}) {
            require(!set.contains(value), "Empty set contains a value");
            require(set.add(value) && !set.add(value), "Duplicate insertion");
            require(set.contains(value), "Value missing");
            require(set.remove(value) && !set.remove(value), "Incorrect removal");
        }
        require(set.snapshot().empty(), "Set not empty");
        std::cout << "PASS set boundaries, duplicates, contains, removal\n";
    }
    {
        ScspQueue queue(1);
        int value = 99;
        require(queue.empty() && !queue.dequeue(value) && value == 99, "Empty dequeue");
        for (int i = 0; i < 100; ++i) {
            require(queue.enqueue(i) && !queue.enqueue(i + 1), "Full queue");
            require(queue.dequeue(value) && value == i, "Ring wrap");
        }
        require(queue.empty(), "Queue not empty");
        bool rejected = false;
        try { ScspQueue invalid(0); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "Zero capacity accepted");
        std::cout << "PASS queue capacity, empty, full, FIFO, ring wrap\n";
    }
    std::vector<int> data(options.items);
    std::iota(data.begin(), data.end(), 0);
    for (bool shuffled : {false, true}) {
        if (shuffled) {
            std::mt19937 generator(options.seed);
            std::shuffle(data.begin(), data.end(), generator);
        }
        const char* name = shuffled ? "random" : "fixed";
        for (int count = 1; count <= options.threads; ++count) {
            FineSet writers;
            runSet(writers, data, count, 0, Scenario::Writers, options.timeout);
            FineSet readers;
            runSet(readers, data, 0, count, Scenario::Readers, options.timeout);
            FineSet duplicates;
            runSet(duplicates, data, count, 0, Scenario::Writers, options.timeout, true);
            std::cout << "PASS set " << name << " writers/readers/duplicates, threads=" << count << '\n';
        }
        for (int writers = 1; writers < options.threads; ++writers) {
            for (int readers = 1; writers + readers <= options.threads; ++readers) {
                FineSet set;
                runSet(set, data, writers, readers, Scenario::Mixed, options.timeout);
                std::cout << "PASS set " << name << " mixed " << writers << '+' << readers << '\n';
            }
        }
        for (auto scenario : {Scenario::Writers, Scenario::Readers, Scenario::Mixed}) {
            ScspQueue queue(scenario == Scenario::Mixed ? options.capacity : options.items);
            runQueue(queue, data, scenario, options.timeout);
        }
        std::cout << "PASS queue " << name << " writers, readers, mixed (1+1)\n";
    }
}
