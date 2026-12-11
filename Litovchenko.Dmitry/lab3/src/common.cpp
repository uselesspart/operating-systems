#include "common.h"

#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>

static int g_failures = 0;

double now_sec() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

void check_report(bool ok, const char* expr, const char* file, int line, const char* what) {
    if (ok) return;
    fetch_add(&g_failures, 1);
    std::fprintf(stderr, "  FAIL %s:%d: %s [%s]\n", file, line, what, expr);
}

int failures() { return load_acq(&g_failures); }

void Backoff::yield_cpu() { sched_yield(); }

namespace {

struct Ctx {
    int idx;
    const std::function<void(int)>* body;
    pthread_barrier_t* barrier;
    double* elapsed;
    double* start;
    double* end;
};

void* thread_main(void* p) {
    Ctx* c = static_cast<Ctx*>(p);
    pthread_barrier_wait(c->barrier);
    double t0 = now_sec();
    (*c->body)(c->idx);
    double t1 = now_sec();
    *c->start = t0;
    *c->end = t1;
    *c->elapsed = t1 - t0;
    return nullptr;
}

}

double run_threads(int n, const std::function<void(int)>& body, std::vector<double>& times) {
    times.assign(n, 0.0);
    std::vector<pthread_t> tids(n);
    std::vector<Ctx> ctx(n);
    std::vector<double> starts(n, 0.0), ends(n, 0.0);
    pthread_barrier_t barrier;
    pthread_barrier_init(&barrier, nullptr, static_cast<unsigned>(n) + 1);
    for (int i = 0; i < n; ++i) {
        ctx[i] = Ctx{i, &body, &barrier, &times[i], &starts[i], &ends[i]};
        if (pthread_create(&tids[i], nullptr, thread_main, &ctx[i]) != 0) {
            std::fprintf(stderr, "pthread_create failed\n");
            std::exit(2);
        }
    }
    pthread_barrier_wait(&barrier);
    for (int i = 0; i < n; ++i) pthread_join(tids[i], nullptr);
    pthread_barrier_destroy(&barrier);

    double first = starts[0], last = ends[0];
    for (int i = 1; i < n; ++i) {
        if (starts[i] < first) first = starts[i];
        if (ends[i] > last) last = ends[i];
    }
    return last - first;
}

Sets make_sets(int n, int threads, Mode mode, unsigned seed) {
    Sets sets(threads);
    if (mode == Mode::Fixed) {
        for (int v = 0; v < n; ++v) sets[v % threads].push_back(v);
        return sets;
    }
    std::vector<int> all(n);
    for (int i = 0; i < n; ++i) all[i] = i;
    std::mt19937 rng(seed);
    std::shuffle(all.begin(), all.end(), rng);
    for (int i = 0; i < n; ++i) sets[i % threads].push_back(all[i]);
    return sets;
}

int effective_max_threads(const Config& cfg) {
    if (cfg.max_threads > 0) return cfg.max_threads;
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    return cores > 0 ? static_cast<int>(cores) : 2;
}

std::vector<std::pair<int, int>> thread_combinations(int max_threads) {
    std::vector<std::pair<int, int>> v;
    for (int w = 1; w < max_threads; ++w)
        for (int r = 1; w + r <= max_threads; ++r) v.emplace_back(w, r);
    return v;
}
