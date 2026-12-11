#include <cstdio>
#include <random>

#include "common.h"
#include "lazy_set.h"

static const char* mode_name(Mode m) { return m == Mode::Fixed ? "fixed" : "random"; }

void test_set_writers(const Config& cfg) {
    int W = cfg.writers, n = cfg.items;
    std::printf("[set-writers] W=%d items=%d\n", W, n);
    std::vector<double> times;

    {
        LazySet set;
        Sets ws = make_sets(n, W, Mode::Random, cfg.seed);
        int bad = 0;
        run_threads(W, [&](int id) {
            for (int v : ws[id])
                if (!set.add(v)) fetch_add(&bad, 1);
        }, times);
        CHECK(bad == 0, "add() нового значения вернул false");
        CHECK(set.size_unsafe() == static_cast<std::size_t>(n), "размер множества != items");
        int missing = 0;
        for (int v = 0; v < n; ++v)
            if (!set.contains(v)) ++missing;
        CHECK(missing == 0, "в множестве нет записанных значений");
        CHECK(!set.add(0) && !set.add(n - 1), "повторный add() вернул true");
        CHECK(!set.contains(n) && !set.contains(-1), "contains() true для чужого значения");
    }
    {
        LazySet set;
        int added = 0;
        run_threads(W, [&](int) {
            int mine = 0;
            for (int v = 0; v < n; ++v)
                if (set.add(v)) ++mine;
            fetch_add(&added, mine);
        }, times);
        CHECK(added == n, "при одновременной записи одного набора add()==true не ровно n раз");
        CHECK(set.size_unsafe() == static_cast<std::size_t>(n), "размер после пересекающейся записи");
    }
    std::printf("  done\n");
}

void test_set_readers(const Config& cfg) {
    int R = cfg.readers, n = cfg.items;
    std::printf("[set-readers] R=%d items=%d\n", R, n);
    LazySet set;
    for (int v = 0; v < n; ++v) set.add(v);
    Sets rs = make_sets(n, R, Mode::Random, cfg.seed);
    std::vector<int> seen(n, 0);
    int bad = 0;
    std::vector<double> times;
    run_threads(R, [&](int id) {
        for (int v : rs[id]) {
            if (set.remove(v))
                fetch_add(&seen[v], 1);
            else
                fetch_add(&bad, 1);
        }
    }, times);
    CHECK(bad == 0, "remove() значения, которое было в множестве, вернул false");
    int wrong = 0;
    for (int v = 0; v < n; ++v)
        if (seen[v] != 1) ++wrong;
    CHECK(wrong == 0, "собранные значения не совпадают с исходными");
    CHECK(set.size_unsafe() == 0, "множество не пусто после чтения");
    CHECK(!set.contains(0) && !set.remove(0), "удалённое значение всё ещё видно");
    std::printf("  done\n");
}

RunResult run_set_common(int W, int R, int n, const Sets& ws, const Sets& rs) {
    LazySet set;
    std::vector<int> seen(n, 0);
    int bad = 0;
    std::vector<double> times;
    RunResult res;
    res.wall_s = run_threads(W + R, [&](int id) {
        if (id < W) {
            for (int v : ws[id])
                if (!set.add(v)) fetch_add(&bad, 1);
        } else {
            for (int v : rs[id - W]) {
                Backoff wait;
                while (!set.remove(v)) wait.pause();
                fetch_add(&seen[v], 1);
            }
        }
    }, times);
    res.writer_s.assign(times.begin(), times.begin() + W);
    res.reader_s.assign(times.begin() + W, times.end());

    CHECK(bad == 0, "add() вернул false для уникального значения");
    int wrong = 0, left = 0;
    for (int v = 0; v < n; ++v) {
        if (seen[v] != 1) ++wrong;
        if (set.contains(v)) ++left;
    }
    CHECK(wrong == 0, "в проверочном массиве есть значения != 1");
    CHECK(left == 0 && set.size_unsafe() == 0, "множество не пусто после общего теста");
    return res;
}

void test_set_common(const Config& cfg) {
    int maxt = effective_max_threads(cfg), n = cfg.items;
    std::printf("[set-common] items=%d max_threads=%d\n", n, maxt);
    for (auto wr : thread_combinations(maxt)) {
        for (Mode m : {Mode::Fixed, Mode::Random}) {
            Sets ws = make_sets(n, wr.first, m, cfg.seed);
            Sets rs = make_sets(n, wr.second, m, cfg.seed + 1);
            int before = failures();
            run_set_common(wr.first, wr.second, n, ws, rs);
            std::printf("  W=%d R=%d %-6s %s\n", wr.first, wr.second, mode_name(m),
                        failures() == before ? "ok" : "FAIL");
        }
    }
}

void test_set_stress(const Config& cfg) {
    const int keys = 32;
    int threads = cfg.writers + cfg.readers;
    int ops = cfg.items;
    std::printf("[set-stress] threads=%d ops/thread=%d keys=%d\n", threads, ops, keys);
    LazySet set;
    std::vector<std::vector<int>> net(threads, std::vector<int>(keys, 0));
    int bad_contains = 0;
    std::vector<double> times;
    run_threads(threads, [&](int id) {
        std::mt19937 rng(cfg.seed * 7919u + static_cast<unsigned>(id));
        for (int i = 0; i < ops; ++i) {
            int k = static_cast<int>(rng() % keys);
            switch (rng() % 3) {
                case 0:
                    if (set.add(k)) ++net[id][k];
                    break;
                case 1:
                    if (set.remove(k)) --net[id][k];
                    break;
                default:
                    set.contains(k);
                    break;
            }
        }
    }, times);
    for (int k = 0; k < keys; ++k) {
        int sum = 0;
        for (int t = 0; t < threads; ++t) sum += net[t][k];
        if (sum != (set.contains(k) ? 1 : 0)) ++bad_contains;
    }
    CHECK(bad_contains == 0, "итоговое состояние множества не согласуется с историей операций");
    std::printf("  done\n");
}
