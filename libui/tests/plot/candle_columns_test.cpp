#include <gtest/gtest.h>

#include <limits>
#include <optional>

#include "ui/plot/Candle.h"
#include "ui/plot/CandleColumns.h"

namespace {
    using scoof::ui::Candle;
    using scoof::ui::CandleColumns;

    Candle flat(const double time, const double price = 100.0) {
        return Candle{.time = time, .open = price, .high = price, .low = price, .close = price, .volume = 1.0};
    }

    // Minutes at 0, 60 and 120, then a gap to 300.
    CandleColumns with_a_gap() {
        CandleColumns candles(60.0);
        for (const double time: {0.0, 60.0, 120.0, 300.0}) {
            EXPECT_TRUE(candles.add(flat(time)));
        }
        return candles;
    }
}

TEST(CandleColumnsTest, OnlyCandlesThatCouldBeAreAdded) {
    CandleColumns candles(60.0);
    EXPECT_TRUE(candles.add({.time = 0, .open = 10, .high = 12, .low = 9, .close = 11, .volume = 3}));

    EXPECT_FALSE(candles.add({.time = 60, .open = 10, .high = 10.5, .low = 9, .close = 11, .volume = 3})); // a high below the close
    EXPECT_FALSE(candles.add({.time = 60, .open = 10, .high = 12, .low = 10.5, .close = 11, .volume = 3})); // a low above the open
    EXPECT_FALSE(candles.add({.time = 60, .open = 10, .high = 12, .low = 9, .close = 11, .volume = -1}));
    EXPECT_FALSE(candles.add({.time = 60, .open = std::numeric_limits<double>::quiet_NaN(), .high = 12, .low = 9, .close = 11, .volume = 3}));
    EXPECT_FALSE(candles.add({.time = 60, .open = 10, .high = std::numeric_limits<double>::infinity(), .low = 9, .close = 11, .volume = 3}));
    EXPECT_FALSE(candles.add(flat(30))); // before the last closes
    EXPECT_EQ(candles.size(), 1u);

    EXPECT_TRUE(candles.add(flat(60)));
    EXPECT_TRUE(candles.add(flat(600))); // after a gap
    ASSERT_EQ(candles.size(), 3u);
    EXPECT_EQ(candles.at(0), (Candle{.time = 0, .open = 10, .high = 12, .low = 9, .close = 11, .volume = 3}));
    EXPECT_EQ(candles.time()[2], 600.0);
    EXPECT_EQ(candles.span(), 60.0);
}

TEST(CandleColumnsTest, ARangeTakesTheCandlesAnyOfWhoseSpanIsInIt) {
    const CandleColumns candles = with_a_gap();
    using Range = CandleColumns::Range;

    EXPECT_EQ(candles.overlapping(30, 130), (Range{0, 3}));
    EXPECT_EQ(candles.overlapping(60, 120), (Range{1, 2})); // ends where the third opens
    EXPECT_EQ(candles.overlapping(-100, 0), (Range{0, 0}));
    EXPECT_TRUE(candles.overlapping(180, 300).empty()); // in the gap
    EXPECT_EQ(candles.overlapping(200, 301), (Range{3, 4}));
    EXPECT_EQ(candles.overlapping(0, 1e9), (Range{0, 4}));
    EXPECT_TRUE(candles.overlapping(120, 60).empty());
}

TEST(CandleColumnsTest, ATimeIsHeldByTheCandleWhoseSpanItIsIn) {
    const CandleColumns candles = with_a_gap();

    EXPECT_EQ(candles.holding(0), std::optional<std::size_t>(0));
    EXPECT_EQ(candles.holding(59.9), std::optional<std::size_t>(0));
    EXPECT_EQ(candles.holding(60), std::optional<std::size_t>(1));
    EXPECT_EQ(candles.holding(359), std::optional<std::size_t>(3));
    EXPECT_FALSE(candles.holding(200)); // in the gap
    EXPECT_FALSE(candles.holding(-1));
    EXPECT_FALSE(candles.holding(360));
    EXPECT_FALSE(CandleColumns(60.0).holding(0));
}
