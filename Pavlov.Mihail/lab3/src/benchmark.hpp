#pragma once

struct Options {
    int elements = 240;
    int threads = 4;
    int writers = 0;
    int readers = 0;
    int repeats = 3;
};

void runBenchmarks(const Options& options);
