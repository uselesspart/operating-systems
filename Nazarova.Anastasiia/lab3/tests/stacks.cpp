#include "locked_stack.hpp"
#include "lockfree_stack.hpp"
#include "runner.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <limits>
#include <unistd.h>
#include <cerrno>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::size_t testThreads() {
    const long count = sysconf(_SC_NPROCESSORS_ONLN);
    require(count >= 2, "Для тестов нужны хотя бы два логических процессора");
    return static_cast<std::size_t>(count);
}

template<class Stack>
void sequential() {
    Stack stack;
    int value = 42;
    require(stack.empty(), "Новый стек не пуст");
    require(!stack.pop(value) && value == 42, "Ошибка чтения пустого стека");
    const std::vector<int> values{0, -1, 0, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()};
    for (int item : values) stack.push(item);
    for (auto item = values.rbegin(); item != values.rend(); ++item) {
        require(!stack.empty(), "Стек потерял элемент");
        require(stack.pop(value) && value == *item, "Нарушен порядок LIFO");
    }
    require(stack.empty() && !stack.pop(value), "Стек не опустел");
}

template<class Stack>
void independentStacks() {
    for (int iteration = 0; iteration < 100; ++iteration) {
        Stack first;
        Stack second;
        first.push(iteration);
        second.push(-iteration);
        int value;
        require(first.pop(value) && value == iteration, "Ошибка первого стека");
        require(second.pop(value) && value == -iteration, "Ошибка второго стека");
        for (int i = 0; i < iteration; ++i) first.push(i);
    }
}

template<class Stack>
void writerOrder() {
    Stack stack;
    const std::size_t writers = std::min<std::size_t>(4, testThreads());
    constexpr int perWriter = 1000;
    std::vector<std::function<void()>> functions;
    for (std::size_t writer = 0; writer < writers; ++writer) {
        functions.emplace_back([&, writer] {
            for (int i = 0; i < perWriter; ++i) stack.push(static_cast<int>(writer) * perWriter + i);
        });
    }
    bool cancelled = false;
    runThreads(functions, cancelled);
    std::vector<int> expected(writers, perWriter - 1);
    int value;
    while (stack.pop(value)) {
        const auto writer = static_cast<std::size_t>(value / perWriter);
        require(writer < writers && value % perWriter == expected[writer], "Нарушен порядок записей потока");
        --expected[writer];
    }
    for (int next : expected) require(next == -1, "Потеряны записи писателя");
}

struct Operation {
    enum Kind { Push, Pop, Empty } kind;
    int value = 0;
    bool result = false;
    unsigned start = 0;
    unsigned finish = 0;
};

bool linearizable(const std::vector<Operation>& operations, std::uint64_t used, const std::vector<int>& stack) {
    if (used == (std::uint64_t{1} << operations.size()) - 1) return true;
    for (std::size_t i = 0; i < operations.size(); ++i) {
        if (used & (std::uint64_t{1} << i)) continue;
        bool ready = true;
        for (std::size_t j = 0; j < operations.size(); ++j) {
            if (operations[j].finish < operations[i].start && !(used & (std::uint64_t{1} << j))) ready = false;
        }
        if (!ready) continue;
        const auto& operation = operations[i];
        auto next = stack;
        if (operation.kind == Operation::Push) next.push_back(operation.value);
        else if (operation.kind == Operation::Empty) {
            if (operation.result != stack.empty()) continue;
        } else {
            if (operation.result == stack.empty()) continue;
            if (operation.result) {
                if (operation.value != stack.back()) continue;
                next.pop_back();
            }
        }
        if (linearizable(operations, used | (std::uint64_t{1} << i), next)) return true;
    }
    return false;
}

template<class Stack>
void histories() {
    const std::size_t threads = std::min<std::size_t>(3, testThreads());
    constexpr std::size_t steps = 4;
    for (int run = 0; run < 100; ++run) {
        Stack stack;
        std::vector<Operation> operations(threads * steps);
        unsigned clock = 0;
        bool cancelled = false;
        std::vector<std::function<void()>> functions;
        for (std::size_t thread = 0; thread < threads; ++thread) {
            functions.emplace_back([&, thread] {
                for (std::size_t step = 0; step < steps; ++step) {
                    auto& operation = operations[thread * steps + step];
                    operation.kind = step == 0 ? Operation::Push : step == 2 ? Operation::Empty : Operation::Pop;
                    operation.value = static_cast<int>(thread);
                    operation.start = __atomic_add_fetch(&clock, 1U, __ATOMIC_SEQ_CST);
                    if (operation.kind == Operation::Push) stack.push(operation.value);
                    else if (operation.kind == Operation::Pop) operation.result = stack.pop(operation.value);
                    else operation.result = stack.empty();
                    operation.finish = __atomic_add_fetch(&clock, 1U, __ATOMIC_SEQ_CST);
                }
            });
        }
        runThreads(functions, cancelled);
        require(linearizable(operations, 0, {}), "История операций не соответствует стеку");
    }
}

template<class Stack>
void concurrent() {
    const auto limit = std::min<std::size_t>(5, testThreads());
    for (std::size_t writers = 1; writers <= limit; ++writers) {
        runScenario<Stack>(1003, writers, 0);
        for (std::size_t readers = 1; readers + writers <= limit; ++readers) {
            runScenario<Stack>(10003, writers, readers);
            runScenario<Stack>(1, writers, readers);
        }
    }
    for (std::size_t readers = 1; readers <= limit; ++readers) runScenario<Stack>(1003, 0, readers);
    runScenario<Stack>(200000, limit / 2, limit - limit / 2);
}

template<class Stack>
void checkStack(const char* name) {
    sequential<Stack>();
    independentStacks<Stack>();
    writerOrder<Stack>();
    histories<Stack>();
    concurrent<Stack>();
    std::cout << name << ": проверки пройдены\n";
}

class DelayedStack : public LockedStack {
public:
    void push(int value) {
        timespec delay{1, 100000000};
        while (nanosleep(&delay, &delay) != 0) {
            if (errno != EINTR) throw std::runtime_error("Ошибка ожидания в тесте");
        }
        LockedStack::push(value);
    }
};

class FailingStack : public LockedStack {
public:
    void push(int) { throw std::runtime_error("Ошибка записи в тесте"); }
};

int main() {
    try {
        checkStack<LockedStack>("Стек с блокировкой");
        checkStack<LockFreeStack>("Стек без блокировок");
        runScenario<DelayedStack>(1, 1, 1);
        std::cout << "Длительное ожидание читателя: проверка пройдена\n";
        bool cancelled = false;
        bool caught = false;
        try {
            runThreads({[] { throw std::runtime_error("Ошибка рабочего потока"); }, [] {}}, cancelled);
        } catch (const std::runtime_error&) {
            caught = true;
        }
        require(caught && cancelled, "Ошибка потока не передана основной программе");
        caught = false;
        try {
            runScenario<FailingStack>(1, 1, 1);
        } catch (const std::runtime_error&) {
            caught = true;
        }
        require(caught, "Ошибка писателя не передана основной программе");
        std::cout << "Обработка ошибок потоков: проверка пройдена\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
