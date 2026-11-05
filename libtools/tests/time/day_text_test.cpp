// Tests for parse_day(): what the programs' --from and --to read days with.

#include <gtest/gtest.h>

#include <chrono>

#include "tools/time/DayText.h"

namespace {
    using namespace std::chrono;
    using scoof::parse_day;
}

TEST(DayTextTest, ReadsADay) {
    EXPECT_EQ(parse_day("2026-10-01"), sys_days(2026y / October / 1d));
    EXPECT_EQ(parse_day("1970-01-01"), sys_days{});
}

TEST(DayTextTest, TakesTheLeapDayOfALeapYearAlone) {
    EXPECT_EQ(parse_day("2024-02-29"), sys_days(2024y / February / 29d));
    EXPECT_FALSE(parse_day("2026-02-29"));
}

TEST(DayTextTest, RefusesADayNoMonthHas) {
    EXPECT_FALSE(parse_day("2026-02-30"));
    EXPECT_FALSE(parse_day("2026-04-31"));
    EXPECT_FALSE(parse_day("2026-13-01"));
}

TEST(DayTextTest, RefusesWhatIsNoDay) {
    EXPECT_FALSE(parse_day(""));
    EXPECT_FALSE(parse_day("1 October"));
    EXPECT_FALSE(parse_day("2026-10"));
}

TEST(DayTextTest, RefusesAnythingAfterTheDay) {
    EXPECT_FALSE(parse_day("2026-10-01T10"));
    EXPECT_FALSE(parse_day("2026-10-01 "));
}
