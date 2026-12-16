#include "daemon/schedule.hpp"

#include <chrono>
#include <string>
#include <vector>

#include "config/config.hpp"
#include "test_harness.hpp"

namespace {

lab1::Rule rule(int intervalSeconds) {
    lab1::Rule result;
    result.intervalSeconds = intervalSeconds;
    return result;
}

lab1::Schedule::TimePoint at(int seconds) {
    return lab1::Schedule::TimePoint(std::chrono::seconds(seconds));
}

}  // namespace

LAB1_TEST(ScheduleMakesEveryRuleDueImmediately) {
    lab1::Schedule schedule;
    schedule.reset({rule(5), rule(10)}, at(100));
    CHECK_EQ(schedule.size(), static_cast<std::size_t>(2));
    CHECK(schedule.isDue(0, at(100)));
    CHECK(schedule.isDue(1, at(100)));
    CHECK(schedule.nextDeadline() == at(100));
}

LAB1_TEST(SchedulePicksTheEarliestDeadline) {
    lab1::Schedule schedule;
    schedule.reset({rule(10), rule(3)}, at(100));
    schedule.advance(0, at(100));
    schedule.advance(1, at(100));
    CHECK(schedule.nextDeadline() == at(103));
}

LAB1_TEST(ScheduleKeepsTheConfiguredInterval) {
    lab1::Schedule schedule;
    schedule.reset({rule(2)}, at(100));
    schedule.advance(0, at(100));
    CHECK(schedule.nextDeadline() == at(102));
    CHECK(!schedule.isDue(0, at(101)));
    CHECK(schedule.isDue(0, at(102)));
}

LAB1_TEST(ScheduleDoesNotCatchUpAfterBeingLate) {
    lab1::Schedule schedule;
    schedule.reset({rule(2)}, at(100));
    schedule.advance(0, at(100));
    // The pass at 102 was delayed until 110: the rule fires again in two
    // seconds instead of immediately making up four missed periods.
    schedule.advance(0, at(110));
    CHECK(schedule.nextDeadline() == at(112));
}

LAB1_TEST(ScheduleIntervalsAreIndependent) {
    lab1::Schedule schedule;
    schedule.reset({rule(1), rule(4)}, at(0));
    CHECK(schedule.isDue(0, at(0)));
    CHECK(schedule.isDue(1, at(0)));

    schedule.advance(0, at(0));
    CHECK(!schedule.isDue(0, at(0)));
    CHECK(schedule.nextDeadline() == at(0));

    schedule.advance(1, at(0));
    CHECK(schedule.nextDeadline() == at(1));

    schedule.advance(0, at(1));
    CHECK(schedule.nextDeadline() == at(2));
    CHECK(!schedule.isDue(1, at(3)));
    CHECK(schedule.isDue(1, at(4)));
}

LAB1_TEST(ScheduleWithoutRulesNeverBecomesDue) {
    lab1::Schedule schedule;
    schedule.reset({}, at(100));
    CHECK(schedule.empty());
    CHECK(schedule.nextDeadline() == lab1::Schedule::TimePoint::max());
    CHECK(!schedule.isDue(0, at(100)));
}