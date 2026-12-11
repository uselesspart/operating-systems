# Лабораторная работа №3. Параллельные структуры данных (вариант 13)

Реализованы структуры 4 и 5:

- ленивое множество `LazySet` (`include/lazy_set.h`, `src/lazy_set.cpp`);
- очередь SCSP wait-free `ScspQueue` (`include/scsp_queue.h`).

Используются только pthread и атомарные builtin-функции GCC (`include/atomic_ops.h`).

## Сборка и запуск

```bash
./build.sh
./concurrent_ds [--test NAME] [--writers N] [--readers N] [--items N] [--runs N] [--max-threads N] [--seed N]
```

`NAME`: `all` (по умолчанию), `set-writers`, `set-readers`, `set-common`, `set-stress`,
`queue-writers`, `queue-readers`, `queue-common`, `bench`.

Значения по умолчанию: 2 писателя, 2 читателя, 20000 элементов, 5 запусков, потоков не больше числа ядер.
Очередь SCSP всегда работает с одним писателем и одним читателем.

## Сценарии

- `set-writers`, `set-readers`, `set-common` — проверка писателей, читателей и общий тест с проверочным
  массивом для всех пар `(W, R)`, где `W + R <= max_threads`, на фиксированных и случайных данных.
- `set-stress` — случайные `add/remove/contains`, итоговое состояние сверяется с историей операций.
- `queue-*` — те же проверки для очереди плюс порядок FIFO.
- `bench` — среднее время работы потоков по `--runs` запускам, сравнительная таблица.

Читатель, ждущий данных дольше секунды, вызывает `sched_yield()`.

## Тесты

```bash
./tests/run_tests.sh
```
