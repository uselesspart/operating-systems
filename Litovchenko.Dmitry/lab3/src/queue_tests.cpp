#include <cstdio>

#include "common.h"
#include "scsp_queue.h"

static void note_single(const char* what, int requested) {
    if (requested != 1)
        std::printf("  (SCSP-очередь: %s ограничено одним потоком, запрошено %d)\n", what, requested);
}

void test_queue_writers(const Config& cfg) {
    int n = cfg.items;
    std::printf("[queue-writers] W=1 items=%d\n", n);
    note_single("число писателей", cfg.writers);
    ScspQueue q;
    std::vector<double> times;
    run_threads(1, [&](int) {
        for (int v = 0; v < n; ++v) q.enqueue(v);
    }, times);
    int out = -1, wrong = 0, count = 0;
    while (q.dequeue(out)) {
        if (out != count) ++wrong;
        ++count;
    }
    CHECK(count == n, "число элементов в очереди != items");
    CHECK(wrong == 0, "нарушен порядок FIFO");
    CHECK(q.empty(), "очередь не пуста после опустошения");
    std::printf("  done\n");
}

void test_queue_readers(const Config& cfg) {
    int n = cfg.items;
    std::printf("[queue-readers] R=1 items=%d\n", n);
    note_single("число читателей", cfg.readers);
    ScspQueue q;
    for (int v = 0; v < n; ++v) q.enqueue(v);
    int count = 0, wrong = 0;
    std::vector<double> times;
    run_threads(1, [&](int) {
        int out;
        while (q.dequeue(out)) {
            if (out != count) ++wrong;
            ++count;
        }
    }, times);
    CHECK(count == n, "прочитано не items элементов");
    CHECK(wrong == 0, "нарушен порядок FIFO");
    CHECK(q.empty(), "очередь не пуста после чтения");
    int dummy;
    CHECK(!q.dequeue(dummy), "dequeue() из пустой очереди вернул true");
    std::printf("  done\n");
}

RunResult run_queue_common(int n, const std::vector<int>& data) {
    ScspQueue q;
    std::vector<int> seen(n, 0);
    int bad_order = 0;
    std::vector<double> times;
    RunResult res;
    res.wall_s = run_threads(2, [&](int id) {
        if (id == 0) {
            for (int v : data) q.enqueue(v);
        } else {
            for (int i = 0; i < n; ++i) {
                int out;
                Backoff wait;
                while (!q.dequeue(out)) wait.pause();
                if (out != data[i]) ++bad_order;
                fetch_add(&seen[out], 1);
            }
        }
    }, times);
    res.writer_s = {times[0]};
    res.reader_s = {times[1]};
    int wrong = 0;
    for (int v = 0; v < n; ++v)
        if (seen[v] != 1) ++wrong;
    CHECK(wrong == 0, "в проверочном массиве есть значения != 1");
    CHECK(bad_order == 0, "нарушен порядок FIFO");
    CHECK(q.empty(), "очередь не пуста после общего теста");
    return res;
}

void test_queue_common(const Config& cfg) {
    std::printf("[queue-common] W=1 R=1 items=%d\n", cfg.items);
    note_single("число писателей", cfg.writers);
    for (Mode m : {Mode::Fixed, Mode::Random}) {
        Sets ws = make_sets(cfg.items, 1, m, cfg.seed);
        int before = failures();
        run_queue_common(cfg.items, ws[0]);
        std::printf("  %-6s %s\n", m == Mode::Fixed ? "fixed" : "random",
                    failures() == before ? "ok" : "FAIL");
    }
}
