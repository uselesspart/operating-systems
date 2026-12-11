#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "common.h"

static void usage(const char* prog) {
    std::printf(
        "Использование: %s [--test NAME] [--writers N] [--readers N] [--items N]\n"
        "                  [--runs N] [--max-threads N] [--seed N]\n\n"
        "NAME: all (по умолчанию), set-writers, set-readers, set-common, set-stress,\n"
        "      queue-writers, queue-readers, queue-common, bench\n"
        "  --writers/--readers  потоки в тестах писателей/читателей/stress (по умолчанию 2/2)\n"
        "  --items              сколько значений 0..items-1 проходит через структуру (20000)\n"
        "  --runs               число запусков для усреднения в bench (5)\n"
        "  --max-threads        предел одновременных потоков в общем тесте и bench (число ядер)\n"
        "  SCSP-очередь всегда работает с одним писателем и одним читателем.\n",
        prog);
}

static bool parse_int(const char* s, long lo, long* out) {
    char* end = nullptr;
    long v = std::strtol(s, &end, 10);
    if (end == s || *end != '\0' || v < lo) return false;
    *out = v;
    return true;
}

int main(int argc, char** argv) {
    Config cfg;
    std::string test = "all";
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--help" || a == "-h") {
            usage(argv[0]);
            return 0;
        }
        if (i + 1 >= argc) {
            std::fprintf(stderr, "У параметра %s нет значения\n", a.c_str());
            return 2;
        }
        const char* val = argv[++i];
        long v = 0;
        if (a == "--test") {
            test = val;
        } else if (a == "--writers" && parse_int(val, 1, &v)) {
            cfg.writers = static_cast<int>(v);
        } else if (a == "--readers" && parse_int(val, 1, &v)) {
            cfg.readers = static_cast<int>(v);
        } else if (a == "--items" && parse_int(val, 1, &v)) {
            cfg.items = static_cast<int>(v);
        } else if (a == "--runs" && parse_int(val, 1, &v)) {
            cfg.runs = static_cast<int>(v);
        } else if (a == "--max-threads" && parse_int(val, 2, &v)) {
            cfg.max_threads = static_cast<int>(v);
        } else if (a == "--seed" && parse_int(val, 0, &v)) {
            cfg.seed = static_cast<unsigned>(v);
        } else {
            std::fprintf(stderr, "Неверный параметр или значение: %s %s\n", a.c_str(), val);
            usage(argv[0]);
            return 2;
        }
    }

    bool all = test == "all", known = false;
    auto want = [&](const char* name) {
        bool w = all || test == name;
        known = known || w;
        return w;
    };
    if (want("set-writers")) test_set_writers(cfg);
    if (want("set-readers")) test_set_readers(cfg);
    if (want("set-common")) test_set_common(cfg);
    if (want("set-stress")) test_set_stress(cfg);
    if (want("queue-writers")) test_queue_writers(cfg);
    if (want("queue-readers")) test_queue_readers(cfg);
    if (want("queue-common")) test_queue_common(cfg);
    if (want("bench")) run_benchmark(cfg);
    if (!known) {
        std::fprintf(stderr, "Неизвестный тест: %s\n", test.c_str());
        usage(argv[0]);
        return 2;
    }

    int f = failures();
    std::printf("\n%s (ошибок: %d)\n", f == 0 ? "ВСЕ ПРОВЕРКИ ПРОЙДЕНЫ" : "ЕСТЬ ОШИБКИ", f);
    return f == 0 ? 0 : 1;
}
