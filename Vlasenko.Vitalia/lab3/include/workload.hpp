#pragma once

#include <cstddef>
#include <vector>

enum class ContainerType {
    Queue,
    Stack
};

struct WorkloadResult {
    std::vector<double> writer_times_ms;
    std::vector<double> reader_times_ms;
};

std::size_t available_cpu_count() noexcept;

WorkloadResult run_workload(ContainerType type,
                            std::size_t writers,
                            std::size_t readers,
                            std::size_t items,
                            std::size_t queue_capacity = 0);