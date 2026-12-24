#include "stacks.h"

#include <cassert>
#include <vector>

struct LockFreeStackTest {
    static void paused_reader() {
        LockFreeStack stack;
        stack.push(73);
        auto* slot = stack.protect(stack.head_);
        int value;
        assert(stack.pop(value) && value == 73);
        assert(stack.retired_ == slot->node);

        // Пока первый читатель остановлен, остальные узлы можно удалять.
        for (int i = 0; i < 10000; ++i) {
            stack.push(i);
            assert(stack.pop(value) && value == i);
            assert(stack.retired_ == slot->node && !stack.retired_->retired_next);
        }
        assert(slot->node->value == 73);
        slot->node = nullptr;
        assert(!stack.pop(value));
        assert(!stack.retired_);

        // Оставляем деструктору один отложенный и один обычный узел.
        stack.push(1);
        slot = stack.protect(stack.head_);
        assert(stack.pop(value) && value == 1);
        slot->node = nullptr;
        stack.push(2);
    }
};

constexpr int workers = 8;
constexpr int rounds = 25000;

struct Task {
    LockFreeStack* stack;
    pthread_barrier_t* barrier;
    int* seen;
    int first;
};

static void* alternate(void* raw) {
    auto& task = *static_cast<Task*>(raw);
    pthread_barrier_wait(task.barrier);
    for (int i = 0; i < rounds; ++i) {
        task.stack->push(task.first + i);
        int value;
        assert(task.stack->pop(value));
        assert(value >= 0 && value < workers * rounds);
        __atomic_fetch_add(&task.seen[value], 1, __ATOMIC_RELAXED);
    }
    return nullptr;
}

int main() {
    LockFreeStackTest::paused_reader();
    LockFreeStack stack;
    std::vector<int> seen(workers * rounds);
    pthread_barrier_t barrier;
    pthread_check(pthread_barrier_init(&barrier, nullptr, workers));
    pthread_t threads[workers];
    Task tasks[workers];
    for (int i = 0; i < workers; ++i) {
        tasks[i] = {&stack, &barrier, seen.data(), i * rounds};
        pthread_check(pthread_create(&threads[i], nullptr, alternate, &tasks[i]));
    }
    for (auto thread : threads) pthread_check(pthread_join(thread, nullptr));
    pthread_check(pthread_barrier_destroy(&barrier));
    assert(stack.empty());
    for (int visits : seen) assert(visits == 1);
    std::puts("Проверки отложенного удаления и повторного использования стека пройдены");
}
