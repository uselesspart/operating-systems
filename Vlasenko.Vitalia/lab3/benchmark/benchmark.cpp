#include "benchmark.hpp"
#include "workload.hpp"

#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace {

WorkloadResult zero_result(std::size_t writers, std::size_t readers) {
    return {std::vector<double>(writers, 0.0),
            std::vector<double>(readers, 0.0)};
}

void add_times(std::vector<double>& sum,
               const std::vector<double>& times) {
    for (std::size_t i = 0; i < sum.size(); ++i) {
        sum[i] += times[i];
    }
}

void accumulate(WorkloadResult& sum, const WorkloadResult& sample) {
    add_times(sum.writer_times_ms, sample.writer_times_ms);
    add_times(sum.reader_times_ms, sample.reader_times_ms);
}

void average(WorkloadResult& result, std::size_t runs) {
    for (auto& time : result.writer_times_ms) {
        time /= static_cast<double>(runs);
    }

    for (auto& time : result.reader_times_ms) {
        time /= static_cast<double>(runs);
    }
}

void print_rows(const std::string& scenario, const std::string& role,
                const std::vector<double>* queue,
                const std::vector<double>& stack) {
    for (std::size_t i = 0; i < stack.size(); ++i) {
        std::cout << std::left
                  << std::setw(20) << scenario
                  << std::setw(15) << role + std::to_string(i + 1)
                  << std::right;

        if (queue != nullptr) {
            std::cout << std::setw(16) << (*queue)[i];
        } else {
            std::cout << std::setw(16) << "-";
        }

        std::cout << std::setw(16) << stack[i] << '\n';
    }
}

void compare(const char* scenario, std::size_t writers,
             std::size_t readers, const BenchmarkConfig& config) {
    auto queue_result = zero_result(writers, readers);
    auto stack_result = zero_result(writers, readers);

    run_workload(ContainerType::Queue, writers, readers, config.items);
    run_workload(ContainerType::Stack, writers, readers, config.items);

    for (std::size_t i = 0; i < config.runs; ++i) {
        // Чередуем порядок запуска, чтобы уменьшить систематический сдвиг.
        if (i % 2 == 0) {
            accumulate(queue_result, run_workload(
                ContainerType::Queue, writers, readers, config.items));

            accumulate(stack_result, run_workload(
                ContainerType::Stack, writers, readers, config.items));
        } else {
            accumulate(stack_result, run_workload(
                ContainerType::Stack, writers, readers, config.items));

            accumulate(queue_result, run_workload(
                ContainerType::Queue, writers, readers, config.items));
        }
    }

    average(queue_result, config.runs);
    average(stack_result, config.runs);

    print_rows(scenario, "Writer ", &queue_result.writer_times_ms,
               stack_result.writer_times_ms);

    print_rows(scenario, "Reader ", &queue_result.reader_times_ms,
               stack_result.reader_times_ms);
}

void measure_stack(const BenchmarkConfig& config) {
    const auto writers = config.stack_writers;
    const auto readers = config.stack_readers;

    auto result = zero_result(writers, readers);

    run_workload(ContainerType::Stack, writers, readers, config.items);

    for (std::size_t i = 0; i < config.runs; ++i) {
        accumulate(result, run_workload(
            ContainerType::Stack, writers, readers, config.items));
    }

    average(result, config.runs);

    const std::string scenario = "Stack " + std::to_string(writers) +
                                 "W/" + std::to_string(readers) + "R";

    print_rows(scenario, "Writer ", nullptr, result.writer_times_ms);
    print_rows(scenario, "Reader ", nullptr, result.reader_times_ms);
}

}

void run_benchmark(const BenchmarkConfig& config) {
    std::cout << "Available CPUs: " << available_cpu_count() << '\n'
              << "Items: " << config.items << '\n'
              << "Measured runs: " << config.runs << '\n'
              << "One warm-up run per structure and scenario\n\n"
              << std::left
              << std::setw(20) << "Scenario"
              << std::setw(15) << "Thread"
              << std::right
              << std::setw(16) << "Queue (ms)"
              << std::setw(16) << "Stack (ms)" << '\n'
              << std::string(67, '-') << '\n'
              << std::fixed << std::setprecision(3);

    compare("Writers only", 1, 0, config);
    compare("Readers only", 0, 1, config);

    if (available_cpu_count() >= 2) {
        compare("Mixed 1W/1R", 1, 1, config);
    }

    if (config.extra_stack) {
        measure_stack(config);
    }

    std::cout << "\nAll benchmark workloads passed validation\n";
}