#include <gtest/gtest.h>

#include <cstddef>

#include "ui/plot/Candle.h"
#include "ui/plot/CandleColumns.h"
#include "ui/plot/CandleLevels.h"

namespace {
    using scoof::ui::Candle;
    using scoof::ui::CandleColumns;
    using scoof::ui::CandleLevels;

    constexpr double MINUTE = 60.0;
    constexpr double HOUR = 3600.0;

    // `count` minutes from `first`, each opening at the close of the one before, the n-th a
    // price of 100 + n, its volume n + 1.
    CandleColumns minutes(const double first, const std::size_t count) {
        CandleColumns candles(MINUTE);
        double price = 100.0;
        for (std::size_t n = 0; n < count; ++n) {
            const double next = price + 1.0;
            EXPECT_TRUE(candles.add({.time = first + MINUTE * static_cast<double>(n), .open = price, .high = next + 0.5, .low = price - 0.5, .close = next,
                                     .volume = static_cast<double>(n + 1)}));
            price = next;
        }
        return candles;
    }
}

TEST(CandleLevelsTest, MergedCandlesOpenAtMultiplesOfTheirSpan) {
    // 00:58 to 01:02: two of the first hour, three of the second.
    const CandleColumns hours = CandleLevels::merge(minutes(58 * MINUTE, 5), 60);

    EXPECT_EQ(hours.span(), HOUR);
    ASSERT_EQ(hours.size(), 2u);
    EXPECT_EQ(hours.at(0), (Candle{.time = 0, .open = 100, .high = 102.5, .low = 99.5, .close = 102, .volume = 1 + 2}));
    EXPECT_EQ(hours.at(1), (Candle{.time = HOUR, .open = 102, .high = 105.5, .low = 101.5, .close = 105, .volume = 3 + 4 + 5}));
}

TEST(CandleLevelsTest, AGapLeavesNoCandle) {
    CandleColumns candles(MINUTE);
    EXPECT_TRUE(candles.add({.time = 0, .open = 1, .high = 1, .low = 1, .close = 1, .volume = 1}));
    EXPECT_TRUE(candles.add({.time = 3 * HOUR, .open = 2, .high = 2, .low = 2, .close = 2, .volume = 1}));

    const CandleColumns hours = CandleLevels::merge(candles, 60);

    ASSERT_EQ(hours.size(), 2u);
    EXPECT_EQ(hours.time()[0], 0.0);
    EXPECT_EQ(hours.time()[1], 3 * HOUR);
}

TEST(CandleLevelsTest, LevelsStopOnceOneHasASingleCandle) {
    // Ten minutes from midnight: of 1, 2, 5 and 10 minutes, the last a single candle.
    const CandleLevels levels(minutes(0, 10));

    ASSERT_EQ(levels.levels().size(), 4u);
    EXPECT_EQ(levels.levels()[0].size(), 10u);
    EXPECT_EQ(levels.levels()[1].size(), 5u);
    EXPECT_EQ(levels.levels()[2].size(), 2u);
    EXPECT_EQ(levels.levels()[3].size(), 1u);
    EXPECT_EQ(levels.levels()[3].span(), 10 * MINUTE);
    EXPECT_EQ(levels.levels()[3].at(0).volume, 55.0);
    EXPECT_EQ(&levels.candles(), &levels.levels()[0]);

    // None at all, or one, is a level alone.
    EXPECT_EQ(CandleLevels(CandleColumns(MINUTE)).levels().size(), 1u);
    EXPECT_EQ(CandleLevels(minutes(0, 1)).levels().size(), 1u);
}

TEST(CandleLevelsTest, EveryLevelHoldsAllOfTheVolume) {
    // Ten weeks of minutes, from a time no step divides.
    const CandleLevels levels(minutes(7 * MINUTE, 10 * 7 * 1440));

    ASSERT_EQ(levels.levels().size(), CandleLevels::FACTORS.size());
    double total = 0.0;
    for (const double volume: levels.candles().volume()) {
        total += volume;
    }
    for (const CandleColumns& level: levels.levels()) {
        double sum = 0.0;
        for (const double volume: level.volume()) {
            sum += volume;
        }
        EXPECT_DOUBLE_EQ(sum, total) << "of candles of " << level.span() << " s";
        EXPECT_EQ(level.high().back(), levels.candles().high().back());
        EXPECT_EQ(level.open().front(), levels.candles().open().front());
    }
}

TEST(CandleLevelsTest, TheLevelOfAScaleIsTheFinestWideEnough) {
    const CandleLevels levels(minutes(0, 1440 * 30));

    // At a second a pixel a minute is 60 pixels wide.
    EXPECT_EQ(levels.level_for(1.0, 4.0).span(), MINUTE);
    EXPECT_EQ(levels.level_for(15.0, 4.0).span(), MINUTE);
    // At a minute a pixel, 4 pixels need 4 minutes: of 5.
    EXPECT_EQ(levels.level_for(MINUTE, 4.0).span(), 5 * MINUTE);
    // Wider than any: the coarsest.
    EXPECT_EQ(&levels.level_for(1e9, 4.0), &levels.levels().back());
}
