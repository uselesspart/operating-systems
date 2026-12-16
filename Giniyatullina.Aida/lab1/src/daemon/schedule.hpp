#pragma once

#include <chrono>
#include <cstddef>
#include <vector>

#include "config/config.hpp"

namespace lab1 {

class Schedule {
 public:
    using TimePoint = std::chrono::steady_clock::time_point;

    void reset(const std::vector<Rule>& rules, TimePoint now);
    TimePoint nextDeadline() const;
    bool isDue(std::size_t index, TimePoint now) const;
    void advance(std::size_t index, TimePoint now);

    std::size_t size() const { return deadlines_.size(); }
    bool empty() const { return deadlines_.empty(); }

 private:
    std::vector<TimePoint> deadlines_;
    std::vector<int> intervalsSeconds_;
};

}  // namespace lab1