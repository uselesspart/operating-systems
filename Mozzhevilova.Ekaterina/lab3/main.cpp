#include "stacks.h"

#include <charconv>
#include <chrono>
#include <climits>
#include <iomanip>
#include <iostream>
#include <sched.h>
#include <string_view>
#include <vector>

using Clock = std::chrono::steady_clock;

static void check(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

template<class Stack>
void check_lifo() {
    Stack stack;
    int value = 17;
    check(stack.empty() && !stack.pop(value) && value == 17, "Ошибка pop на пустом стеке");
    stack.push(4);
    stack.push(-2);
    stack.push(9);
    for (int expected : {9, -2, 4})
        check(stack.pop(value) && value == expected, "Нарушен порядок LIFO");
    check(stack.empty(), "Стек должен быть пуст");
}

static void record(std::vector<int>& seen, int value) {
    check(value >= 0 && static_cast<unsigned>(value) < seen.size(), "Число вне диапазона");
    __atomic_fetch_add(&seen[value], 1, __ATOMIC_RELAXED);
}

template<class Stack>
struct Worker {
    Stack* stack;
    pthread_barrier_t* barrier;
    std::vector<int>* seen;
    unsigned* writers_left;
    bool writer;
    unsigned first, step;
    double ms;

    int read() {
        int value;
        if (stack->pop(value)) return value;

        auto wait_start = Clock::now();
        for (;;) {
            // Последний писатель мог добавить число сразу после неудачного pop.
            bool done = __atomic_load_n(writers_left, __ATOMIC_SEQ_CST) == 0;
            if (stack->pop(value)) return value;
            check(!done, "Писатели закончили работу, но данных не хватает");
            if (Clock::now() - wait_start >= std::chrono::seconds(1)) sched_yield();
        }
    }
};

template<class Stack>
void* work(void* raw) {
    auto& task = *static_cast<Worker<Stack>*>(raw);
    pthread_barrier_wait(task.barrier);
    auto start = Clock::now();
    for (unsigned i = task.first; i < task.seen->size(); i += task.step) {
        if (task.writer) task.stack->push(i);
        else record(*task.seen, task.read());
    }
    if (task.writer) __atomic_fetch_sub(task.writers_left, 1, __ATOMIC_SEQ_CST);
    task.ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    return nullptr;
}

template<class Stack>
void run(unsigned writers, unsigned readers, unsigned count, std::vector<double>& times) {
    Stack stack;
    std::vector<int> seen(count);
    if (!writers)
        for (unsigned i = 0; i < count; ++i) stack.push(i);

    unsigned writers_left = writers;
    unsigned total = writers + readers;
    std::vector<pthread_t> threads(total);
    std::vector<Worker<Stack>> tasks(total);
    pthread_barrier_t barrier;
    pthread_check(pthread_barrier_init(&barrier, nullptr, total));
    for (unsigned i = 0; i < total; ++i) {
        bool writer = i < writers;
        tasks[i] = {&stack, &barrier, &seen, &writers_left, writer,
                    writer ? i : i - writers, writer ? writers : readers, 0};
        pthread_check(pthread_create(&threads[i], nullptr, work<Stack>, &tasks[i]));
    }
    for (unsigned i = 0; i < total; ++i) {
        pthread_check(pthread_join(threads[i], nullptr));
        times[i] += tasks[i].ms;
    }
    pthread_check(pthread_barrier_destroy(&barrier));

    if (!readers) {
        int value;
        while (stack.pop(value)) record(seen, value);
    }
    check(stack.empty(), "В стеке остались элементы");
    for (int visits : seen) check(visits == 1, "Элемент потерян или прочитан дважды");
}

static unsigned number(std::string_view text) {
    unsigned value = 0;
    const char* end = text.data() + text.size();
    auto result = std::from_chars(text.data(), end, value);
    check(result.ec == std::errc{} && result.ptr == end && value > 0 && value <= INT_MAX,
          "Ожидается положительное целое число");
    return value;
}

int main(int argc, char** argv) {
    unsigned writers = 2, readers = 2, count = 20000, repeats = 3, max_threads = 0;
    for (int i = 1; i < argc; ++i) {
        std::string_view option = argv[i];
        check(i + 1 < argc, "Пропущено значение параметра");
        unsigned value = number(argv[++i]);
        if (option == "--writers") writers = value;
        else if (option == "--readers") readers = value;
        else if (option == "--items") count = value;
        else if (option == "--repeats") repeats = value;
        else if (option == "--matrix") max_threads = value;
        else check(false, "Неизвестный параметр");
    }
    check_lifo<LockedStack>();
    check_lifo<LockFreeStack>();
    std::cerr << "Проверка LIFO и пустого стека пройдена\n";
    std::cout << "scenario,writers,readers,stack,thread,average_ms\n" << std::fixed << std::setprecision(3);
    auto compare = [&](const char* scenario, unsigned w, unsigned r) {
        std::vector<double> locked(w + r), lock_free(w + r);
        for (unsigned i = 0; i < repeats; ++i) {
            run<LockedStack>(w, r, count, locked);
            run<LockFreeStack>(w, r, count, lock_free);
        }
        for (unsigned i = 0; i < w + r; ++i) {
            std::cout << scenario << ',' << w << ',' << r << ",locked," << i << ',' << locked[i] / repeats << '\n';
            std::cout << scenario << ',' << w << ',' << r << ",lock-free," << i << ',' << lock_free[i] / repeats << '\n';
        }
    };
    if (max_threads) {
        for (unsigned total = 1; total <= max_threads; ++total) {
            compare("writers", total, 0);
            compare("readers", 0, total);
            for (unsigned w = 1; w < total; ++w) compare("mixed", w, total - w);
        }
    } else {
        compare("writers", writers, 0);
        compare("readers", 0, readers);
        compare("mixed", writers, readers);
    }
    std::cerr << "Проверки писателей и читателей пройдены\n";
    if (max_threads != 1) std::cerr << "Проверка смешанного режима пройдена\n";
}
