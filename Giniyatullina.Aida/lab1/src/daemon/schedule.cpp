#include "daemon/schedule.hpp"

#include <algorithm>

namespace lab1 {

void Schedule::reset(const std::vector<Rule>& rules, TimePoint now) {
    deadlines_.assign(rules.size(), now);
    intervalsSeconds_.clear();
    intervalsSeconds_.reserve(rules.size());
    for (const Rule& rule : rules) {
        intervalsSeconds_.push_back(rule.intervalSeconds);
    }
}

Schedule::TimePoint Schedule::nextDeadline() const {
    if (deadlines_.empty()) {
        return TimePoint::max();
    }
    return *std::min_element(deadlines_.begin(), deadlines_.end());
}

bool Schedule::isDue(std::size_t index, TimePoint now) const {
    return index < deadlines_.size() && deadlines_[index] <= now;
}

void Schedule::advance(std::size_t index, TimePoint now) {
    if (index >= deadlines_.size()) {
        return;
    }

    const std::chrono::seconds interval(intervalsSeconds_[index]);
    deadlines_[index] += interval;
    if (deadlines_[index] <= now) {
        deadlines_[index] = now + interval;
    }
}

}  // namespace lab1