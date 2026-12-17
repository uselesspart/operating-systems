#include "rules.hpp"

#include <random>

#include "protocol.hpp"
#include "test_harness.hpp"

LAB2_TEST(RollsRespectAliveState) {
    std::mt19937 random(1234567);
    for (int iteration = 0; iteration < 2000; ++iteration) {
        const int aliveRoll = lab2::roll(random, true);
        const int deadRoll = lab2::roll(random, false);
        CHECK(aliveRoll >= 1 && aliveRoll <= 100);
        CHECK(deadRoll >= 1 && deadRoll <= 50);
    }
}

LAB2_TEST(AliveKidHidesWithinSeventyOverPlayers) {
    CHECK(lab2::evaluateRoll(true, 50, 60, 7) == lab2::Outcome::hidden);
    CHECK(lab2::evaluateRoll(true, 50, 61, 7) == lab2::Outcome::caught);
    CHECK(lab2::evaluateRoll(true, 50, 40, 7) == lab2::Outcome::hidden);
    CHECK(lab2::evaluateRoll(true, 50, 39, 7) == lab2::Outcome::caught);
}

LAB2_TEST(AliveThresholdUsesIntegerQuotient) {
    CHECK(lab2::evaluateRoll(true, 20, 43, 3) == lab2::Outcome::hidden);
    CHECK(lab2::evaluateRoll(true, 20, 44, 3) == lab2::Outcome::caught);
}

LAB2_TEST(DeadKidRevivesWithinTwentyOverPlayers) {
    CHECK(lab2::evaluateRoll(false, 50, 54, 5) == lab2::Outcome::revived);
    CHECK(lab2::evaluateRoll(false, 50, 55, 5) == lab2::Outcome::dead);
    CHECK(lab2::evaluateRoll(false, 50, 46, 5) == lab2::Outcome::revived);
    CHECK(lab2::evaluateRoll(false, 50, 45, 5) == lab2::Outcome::dead);
}

LAB2_TEST(OutcomeAliveFlagsAreConsistent) {
    CHECK(lab2::isAlive(lab2::Outcome::hidden));
    CHECK(lab2::isAlive(lab2::Outcome::revived));
    CHECK(!lab2::isAlive(lab2::Outcome::caught));
    CHECK(!lab2::isAlive(lab2::Outcome::dead));
    CHECK_EQ(lab2::maximumRoll(true), 100);
    CHECK_EQ(lab2::maximumRoll(false), 50);
}

LAB2_TEST(AllDeadStreakResetsAndGrows) {
    CHECK_EQ(lab2::updateAllDeadStreak(0, false), 0);
    CHECK_EQ(lab2::updateAllDeadStreak(1, false), 0);
    CHECK_EQ(lab2::updateAllDeadStreak(0, true), 1);
    CHECK_EQ(lab2::updateAllDeadStreak(1, true), 2);
}

LAB2_TEST(ProtocolMessageHasStableLayout) {
    CHECK_EQ(sizeof(lab2::Message), static_cast<std::size_t>(16));
    CHECK_EQ(lab2::Message{}.magic, lab2::kMessageMagic);
}