#include <gtest/gtest.h>

#include <chrono>
#include <limits>
#include <string>
#include <vector>

#include "ui/plot/time/TimeTick.h"
#include "ui/plot/time/TimeTicks.h"

namespace {
    using scoof::ui::time_ticks;
    using scoof::ui::TimeTick;
    using namespace std::chrono;

    constexpr double HOUR = 3600.0;
    constexpr double DAY = 86400.0;

    // Seconds since the epoch of a day, and of a time of it.
    double at(const year_month_day day, const double seconds_in = 0.0) {
        return static_cast<double>(sys_seconds(sys_days(day)).time_since_epoch().count()) + seconds_in;
    }

    std::vector<std::string> labels_of(const std::vector<TimeTick>& ticks) {
        std::vector<std::string> labels;
        for (const TimeTick& tick: ticks) {
            labels.push_back(tick.label);
        }
        return labels;
    }

    constexpr year_month_day NOV_7 = year(2026) / 11 / 7;
    constexpr year_month_day NOV_8 = year(2026) / 11 / 8;
}

TEST(TimeTicksTest, WithinADayTheyAreTimesButMidnightIsADate) {
    const auto ticks = time_ticks(at(NOV_7, 22 * HOUR), at(NOV_8, 2 * HOUR), 1800.0);

    EXPECT_EQ(labels_of(ticks), (std::vector<std::string>{"22:00", "22:30", "23:00", "23:30", "Nov 8", "00:30", "01:00", "01:30", "02:00"}));
    EXPECT_EQ(ticks.front().time, at(NOV_7, 22 * HOUR));
    EXPECT_EQ(ticks[4].time, at(NOV_8));
}

TEST(TimeTicksTest, TheStepIsTheFinestThatLeavesTheRoomAskedFor) {
    // 50 minutes apart at least: hours, from midnight.
    const auto hours = time_ticks(at(NOV_8, 0.5 * HOUR), at(NOV_8, 4.5 * HOUR), 3000.0);
    EXPECT_EQ(labels_of(hours), (std::vector<std::string>{"01:00", "02:00", "03:00", "04:00"}));
    // 5 hours: of 6, at the hours a day divides into.
    const auto quarters = time_ticks(at(NOV_7), at(NOV_8, 13 * HOUR), 5 * HOUR);
    EXPECT_EQ(labels_of(quarters), (std::vector<std::string>{"Nov 7", "06:00", "12:00", "18:00", "Nov 8", "06:00", "12:00"}));
}

TEST(TimeTicksTest, DaysAreCountedFromTheFirstOfEachMonth) {
    const auto ticks = time_ticks(at(year(2026) / 10 / 26), at(year(2026) / 11 / 12), 2 * DAY);

    EXPECT_EQ(labels_of(ticks), (std::vector<std::string>{"27", "29", "31", "Nov", "3", "5", "7", "9", "11"}));
    // At 5 days, the 31st of a month is too near the next month's 1st.
    const auto fives = time_ticks(at(year(2026) / 10 / 20), at(year(2026) / 11 / 8), 5 * DAY);
    EXPECT_EQ(labels_of(fives), (std::vector<std::string>{"21", "26", "Nov", "6"}));
}

TEST(TimeTicksTest, MonthsAreNamedAndJanuaryIsItsYear) {
    const auto ticks = time_ticks(at(year(2026) / 6 / 1), at(year(2027) / 3 / 31), 40 * DAY);

    EXPECT_EQ(labels_of(ticks), (std::vector<std::string>{"Jul", "Sep", "Nov", "2027", "Mar"}));
    EXPECT_EQ(ticks[3].time, at(year(2027) / 1 / 1));
}

TEST(TimeTicksTest, YearsAreAtMultiplesOfTheirStep) {
    const auto ticks = time_ticks(at(year(1999) / 6 / 1), at(year(2030) / 1 / 1), 3 * 365 * DAY);

    EXPECT_EQ(labels_of(ticks), (std::vector<std::string>{"2000", "2005", "2010", "2015", "2020", "2025", "2030"}));
}

TEST(TimeTicksTest, NewYearsMidnightIsItsYearAtAnyStep) {
    const auto ticks = time_ticks(at(year(2026) / 12 / 31, 22 * HOUR), at(year(2027) / 1 / 1, 2 * HOUR), HOUR);

    EXPECT_EQ(labels_of(ticks), (std::vector<std::string>{"22:00", "23:00", "2027", "01:00", "02:00"}));
}

TEST(TimeTicksTest, NoRangeOrNoRoomGivesFewOrNone) {
    EXPECT_TRUE(time_ticks(at(NOV_8), at(NOV_8), 60.0).empty());
    EXPECT_TRUE(time_ticks(at(NOV_8), at(NOV_7), 60.0).empty());
    EXPECT_TRUE(time_ticks(at(NOV_7), at(NOV_8), std::numeric_limits<double>::quiet_NaN()).empty());
    EXPECT_TRUE(time_ticks(-1e15, 1e15, 60.0).empty());
    // Asked for no room at all, a thousand at most.
    EXPECT_LE(time_ticks(at(NOV_7), at(year(2027) / 11 / 7), 0.0).size(), 1001u);
    // Before the epoch too.
    EXPECT_EQ(labels_of(time_ticks(at(year(1969) / 12 / 31, 23 * HOUR), at(year(1970) / 1 / 1, HOUR), HOUR)), (std::vector<std::string>{"23:00", "1970", "01:00"}));
}
