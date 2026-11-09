#include <gtest/gtest.h>

#include <optional>

#include "ui/plot/candle/CandleColumns.h"
#include "ui/plot/candle/details/CandleLimits.h"

namespace {
    using scoof::ui::CandleColumns;
    using scoof::ui::details::CandleLimits;
    using Extremes = CandleColumns::Extremes;
}

TEST(CandleLimitsTest, ThePricesAreAboveTheVolumes) {
    // Prices of 100 to 200, a fifth of the height the volumes'.
    const CandleLimits limits = CandleLimits::of(Extremes{.low = 100, .high = 200, .volume = 50}, 0.2);

    EXPECT_DOUBLE_EQ(limits.price_high, 205.0); // 5% over the highest
    EXPECT_DOUBLE_EQ(limits.labelled_from, 95.0);
    // The lowest low a fifth of the height up: (105 of prices) / 0.8 in all.
    const double height = limits.price_high - limits.price_low;
    EXPECT_DOUBLE_EQ(height, 105.0 / 0.8);
    EXPECT_DOUBLE_EQ((100.0 - limits.price_low) / height, 0.2);
    // The most volume reaches as high as the volumes' share.
    EXPECT_DOUBLE_EQ(50.0 / limits.volume_high, 0.2);
}

TEST(CandleLimitsTest, NoVolumesLeaveThePricesAllOfTheHeight) {
    const CandleLimits limits = CandleLimits::of(Extremes{.low = 100, .high = 200, .volume = 50}, 0.0);

    EXPECT_DOUBLE_EQ(limits.price_low, 100.0);
    EXPECT_DOUBLE_EQ(limits.price_high, 205.0);
    EXPECT_DOUBLE_EQ(limits.volume_high, 1.0);
}

TEST(CandleLimitsTest, AShareTooLargeIsTheLargest) {
    const CandleLimits most = CandleLimits::of(Extremes{.low = 100, .high = 200, .volume = 50}, 0.9);
    const CandleLimits beyond = CandleLimits::of(Extremes{.low = 100, .high = 200, .volume = 50}, 5.0);
    const CandleLimits below = CandleLimits::of(Extremes{.low = 100, .high = 200, .volume = 50}, -1.0);

    EXPECT_DOUBLE_EQ(beyond.price_low, most.price_low);
    EXPECT_DOUBLE_EQ(beyond.volume_high, most.volume_high);
    EXPECT_DOUBLE_EQ(below.price_low, 100.0);
}

TEST(CandleLimitsTest, OnePriceOrNoneStillHasARange) {
    // Candles all of one price: half a unit either side.
    const CandleLimits flat = CandleLimits::of(Extremes{.low = 7, .high = 7, .volume = 0}, 0.2);
    EXPECT_LT(flat.price_low, 6.5);
    EXPECT_DOUBLE_EQ(flat.price_high, 7.5 + 0.05);
    EXPECT_DOUBLE_EQ(flat.volume_high, 1.0); // no volume to scale to

    // No candles at all: of 0 to 1.
    const CandleLimits none = CandleLimits::of(std::nullopt, 0.2);
    EXPECT_DOUBLE_EQ(none.price_high, 1.05);
    EXPECT_DOUBLE_EQ(none.labelled_from, -0.05);
    EXPECT_LT(none.price_low, none.labelled_from);
}
