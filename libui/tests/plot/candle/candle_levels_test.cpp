#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <vector>

#include "ui/plot/candle/Candle.h"
#include "ui/plot/candle/CandleColumns.h"
#include "ui/plot/candle/CandleLevels.h"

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
    const CandleColumns hours = CandleLevels::merge(minutes(58 * MINUTE, 5), HOUR);

    EXPECT_EQ(hours.span(), HOUR);
    ASSERT_EQ(hours.size(), 2u);
    EXPECT_EQ(hours.at(0), (Candle{.time = 0, .open = 100, .high = 102.5, .low = 99.5, .close = 102, .volume = 1 + 2}));
    EXPECT_EQ(hours.at(1), (Candle{.time = HOUR, .open = 102, .high = 105.5, .low = 101.5, .close = 105, .volume = 3 + 4 + 5}));
}

TEST(CandleLevelsTest, AGapLeavesNoCandle) {
    CandleColumns candles(MINUTE);
    EXPECT_TRUE(candles.add({.time = 0, .open = 1, .high = 1, .low = 1, .close = 1, .volume = 1}));
    EXPECT_TRUE(candles.add({.time = 3 * HOUR, .open = 2, .high = 2, .low = 2, .close = 2, .volume = 1}));

    const CandleColumns hours = CandleLevels::merge(candles, HOUR);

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

    ASSERT_EQ(levels.levels().size(), CandleLevels::SPANS.size());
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

TEST(CandleLevelsTest, TheLevelsAreOfSpansOfWholeCandles) {
    // Of minutes, every span of SPANS.
    EXPECT_EQ(CandleLevels::level_spans(MINUTE).size(), CandleLevels::SPANS.size() - 1);
    // Of hours, those of whole hours: no 5 or 10 hours, as the factors of minutes would make.
    EXPECT_EQ(CandleLevels::level_spans(HOUR), (std::vector<double>{2 * HOUR, 4 * HOUR, 6 * HOUR, 12 * HOUR, 24 * HOUR, 48 * HOUR, 7 * 24 * HOUR, 14 * 24 * HOUR, 28 * 24 * HOUR}));
    // Of 15 minutes, none of 2, 5 or 10.
    EXPECT_EQ(CandleLevels::level_spans(15 * MINUTE).front(), 30 * MINUTE);
    // Of days, days and weeks.
    EXPECT_EQ(CandleLevels::level_spans(24 * HOUR), (std::vector<double>{48 * HOUR, 7 * 24 * HOUR, 14 * 24 * HOUR, 28 * 24 * HOUR}));
    // Of the longest, none; of no span, none.
    EXPECT_TRUE(CandleLevels::level_spans(28 * 24 * HOUR).empty());
    EXPECT_TRUE(CandleLevels::level_spans(0.0).empty());
}

TEST(CandleLevelsTest, AnOddSpanIsDoubledWhereTheNextIsFarCoarser) {
    // Of 7 minutes, only weeks are whole multiples: doublings come before them.
    const std::vector<double> spans = CandleLevels::level_spans(7 * MINUTE);
    ASSERT_FALSE(spans.empty());
    EXPECT_EQ(spans.front(), 14 * MINUTE);
    double before = 7 * MINUTE;
    for (const double span: spans) {
        EXPECT_GT(span, before);
        EXPECT_LE(span / before, 10.0) << span << " after " << before;
        EXPECT_EQ(std::fmod(span, 7 * MINUTE), 0.0) << span;
        before = span;
    }
    EXPECT_EQ(spans.back(), 28 * 24 * HOUR);
}

TEST(CandleLevelsTest, AWeeksCandleOpensOnAMonday) {
    // From Thursday 2026-11-05 to the Tuesday after next, of hours.
    CandleColumns candles(HOUR);
    const double thursday = 1'794'096'000.0 - 3 * 24 * HOUR; // 2026-11-08 was a Sunday
    for (int hour = 0; hour < 13 * 24; ++hour) {
        EXPECT_TRUE(candles.add({.time = thursday + hour * HOUR, .open = 1, .high = 1, .low = 1, .close = 1, .volume = 1}));
    }

    const CandleColumns weeks = CandleLevels::merge(candles, 7 * 24 * HOUR);

    ASSERT_EQ(weeks.size(), 3u);
    const double monday = thursday + 4 * 24 * HOUR; // 2026-11-09
    EXPECT_EQ(weeks.time()[0], monday - 7 * 24 * HOUR);
    EXPECT_EQ(weeks.time()[1], monday);
    EXPECT_EQ(weeks.time()[2], monday + 7 * 24 * HOUR);
    EXPECT_EQ(weeks.volume()[0], 4 * 24.0); // Thursday to Sunday
    EXPECT_EQ(weeks.volume()[1], 7 * 24.0);
    EXPECT_EQ(weeks.volume()[2], 2 * 24.0); // Monday and Tuesday
    // A day is from midnight, a Thursday or not.
    EXPECT_EQ(CandleLevels::merge(candles, 24 * HOUR).time()[0], thursday);
}
