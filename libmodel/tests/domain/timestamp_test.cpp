// Tests for Timestamp: that times of one clock work together, and those of two never do.
#include <gtest/gtest.h>

#include <chrono>
#include <concepts>
#include <format>
#include <optional>
#include <sstream>
#include <type_traits>

#include "model/domain/Timestamp.h"

namespace {
    using scoof::LocalTime;
    using scoof::VenueTime;
    using namespace std::chrono_literals;

    // What must not compile, said so that it is checked when this does.
    static_assert(!std::is_convertible_v<VenueTime, LocalTime>);
    static_assert(!std::is_convertible_v<LocalTime, VenueTime>);
    static_assert(!std::is_constructible_v<VenueTime, LocalTime>);
    static_assert(!std::is_constructible_v<LocalTime, VenueTime>);
    static_assert(!std::is_convertible_v<VenueTime, std::chrono::milliseconds>);
    static_assert(!std::is_convertible_v<LocalTime, std::chrono::milliseconds>);
    static_assert(!std::equality_comparable_with<VenueTime, LocalTime>);
    static_assert(!std::three_way_comparable_with<VenueTime, LocalTime>);

    template<typename A, typename B>
    concept Subtracts = requires(const A a, const B b) { a - b; };

    static_assert(Subtracts<VenueTime, VenueTime>);
    static_assert(Subtracts<LocalTime, LocalTime>);
    static_assert(!Subtracts<LocalTime, VenueTime>);
    static_assert(!Subtracts<VenueTime, LocalTime>);

    // Types that hold no more than the time they say.
    static_assert(sizeof(VenueTime) == sizeof(std::chrono::milliseconds));
    static_assert(std::is_trivially_copyable_v<VenueTime>);
}

TEST(Timestamp, StartsAtTheEpochAndComesFromMilliseconds) {
    EXPECT_EQ(VenueTime().since_epoch(), 0ms);
    const VenueTime time = 1500ms;
    EXPECT_EQ(time.since_epoch(), 1500ms);
}

TEST(Timestamp, TimesOfAClockCompareAndSubtract) {
    const LocalTime early = 1000ms;
    const LocalTime late = 1500ms;
    EXPECT_LT(early, late);
    EXPECT_EQ(early, LocalTime(1000ms));
    EXPECT_NE(early, late);
    EXPECT_EQ(late - early, 500ms);
    EXPECT_EQ(early - late, -500ms);
}

TEST(Timestamp, MovesByDurations) {
    const VenueTime time = 1000ms;
    EXPECT_EQ(time + 1s, VenueTime(2000ms));
    EXPECT_EQ(time - 1s, VenueTime(0ms));
}

TEST(Timestamp, ComparesWithPlainMilliseconds) {
    const VenueTime time = 1000ms;
    EXPECT_EQ(time, 1000ms);
    EXPECT_EQ(1000ms, time);
    EXPECT_LT(time, 2000ms);
    EXPECT_EQ(std::optional(time), 1000ms);
}

TEST(Timestamp, CrossingClocksTakesSinceEpoch) {
    const VenueTime venue = 1000ms;
    const LocalTime local = venue.since_epoch();
    EXPECT_EQ(local, 1000ms);
}

TEST(Timestamp, SaysItsTimeAsMilliseconds) {
    EXPECT_EQ(std::format("{}", VenueTime(1500ms)), "1500ms");
    std::ostringstream out;
    out << LocalTime(1500ms);
    EXPECT_EQ(out.str(), "1500ms");
}

TEST(Timestamp, TheVenuesTimeComesFirstWhenThereIsOne) {
    EXPECT_EQ(scoof::venue_or_local(VenueTime(1ms), LocalTime(2ms)), 1ms);
    EXPECT_EQ(scoof::venue_or_local(std::nullopt, LocalTime(2ms)), 2ms);
}
