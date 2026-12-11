#include <cstdio>
#include <numeric>

#include "common.h"

namespace {

double mean(const std::vector<double>& v) {
    return v.empty() ? 0.0 : std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
}

struct Row {
    double writer_ms = 0, reader_ms = 0, wall_ms = 0;
};

void print_header() {
    std::printf("%-10s %-7s %3s %3s %12s %12s %12s\n", "structure", "data", "W", "R", "writer, ms",
                "reader, ms", "wall, ms");
}

void print_row(const char* name, const char* data, int w, int r, const Row& row) {
    std::printf("%-10s %-7s %3d %3d %12.3f %12.3f %12.3f\n", name, data, w, r, row.writer_ms,
                row.reader_ms, row.wall_ms);
}

}

void run_benchmark(const Config& cfg) {
    int n = cfg.items, runs = cfg.runs < 1 ? 1 : cfg.runs;
    int maxt = effective_max_threads(cfg);
    std::printf("[bench] items=%d runs=%d max_threads=%d (среднее по запускам, время потока)\n", n,
                runs, maxt);
    print_header();

    for (Mode m : {Mode::Fixed, Mode::Random}) {
        const char* data = m == Mode::Fixed ? "fixed" : "random";
        for (auto wr : thread_combinations(maxt)) {
            int W = wr.first, R = wr.second;
            Row set_row, queue_row;
            bool with_queue = (W == 1 && R == 1);
            for (int run = 0; run < runs; ++run) {

                unsigned seed = cfg.seed + static_cast<unsigned>(run);
                Sets ws = make_sets(n, W, m, seed);
                Sets rs = make_sets(n, R, m, seed + 1000);
                RunResult a = run_set_common(W, R, n, ws, rs);
                set_row.writer_ms += mean(a.writer_s) * 1e3 / runs;
                set_row.reader_ms += mean(a.reader_s) * 1e3 / runs;
                set_row.wall_ms += a.wall_s * 1e3 / runs;
                if (with_queue) {
                    RunResult b = run_queue_common(n, ws[0]);
                    queue_row.writer_ms += mean(b.writer_s) * 1e3 / runs;
                    queue_row.reader_ms += mean(b.reader_s) * 1e3 / runs;
                    queue_row.wall_ms += b.wall_s * 1e3 / runs;
                }
            }
            print_row("LazySet", data, W, R, set_row);
            if (with_queue) print_row("ScspQueue", data, W, R, queue_row);
        }
    }
}
