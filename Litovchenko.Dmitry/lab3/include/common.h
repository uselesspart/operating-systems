#pragma once
#include <functional>
#include <vector>

#include "atomic_ops.h"

struct Config {
    int writers = 2;
    int readers = 2;
    int items = 20000;
    int runs = 5;
    int max_threads = 0;
    unsigned seed = 1;
};

double now_sec();

void check_report(bool ok, const char* expr, const char* file, int line, const char* what);
int failures();
#define CHECK(cond, what) check_report((cond), #cond, __FILE__, __LINE__, (what))

double run_threads(int n, const std::function<void(int)>& body, std::vector<double>& times);

class Backoff {
public:
    Backoff() : spins_(0), starving_(false), start_(now_sec()) {}
    void pause() {
        if (starving_) {
            yield_cpu();
            return;
        }
        cpu_relax();
        if ((++spins_ & 0x3FF) == 0 && now_sec() - start_ > 1.0) starving_ = true;
    }

private:
    static void yield_cpu();
    unsigned spins_;
    bool starving_;
    double start_;
};

enum class Mode { Fixed, Random };
using Sets = std::vector<std::vector<int>>;

Sets make_sets(int n, int threads, Mode mode, unsigned seed);

std::vector<std::pair<int, int>> thread_combinations(int max_threads);
int effective_max_threads(const Config& cfg);

struct RunResult {
    std::vector<double> writer_s;
    std::vector<double> reader_s;
    double wall_s = 0;
};

RunResult run_set_common(int writers, int readers, int n, const Sets& ws, const Sets& rs);
RunResult run_queue_common(int n, const std::vector<int>& data);

void test_set_writers(const Config& cfg);
void test_set_readers(const Config& cfg);
void test_set_common(const Config& cfg);
void test_set_stress(const Config& cfg);
void test_queue_writers(const Config& cfg);
void test_queue_readers(const Config& cfg);
void test_queue_common(const Config& cfg);
void run_benchmark(const Config& cfg);
