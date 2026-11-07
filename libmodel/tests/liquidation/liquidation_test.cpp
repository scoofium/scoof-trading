// Tests for Liquidation: what it takes, and the order that closes it.

#include <gtest/gtest.h>

#include <chrono>

#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/liquidation/Liquidation.h"
#include "model/order/OrderSide.h"
#include "model/position/PositionSide.h"

namespace {
    using namespace std::chrono_literals;
    using scoof::Liquidation;
    using scoof::OrderSide;
    using scoof::PositionSide;
    using scoof::Price;
    using scoof::Quantity;

    const auto BTC = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT");
}

TEST(LiquidationTest, KeepsWhatItWasGiven) {
    const auto liquidation = Liquidation::from(BTC, PositionSide::Long, Price<>(1012345, 1), Quantity<>(25, 3), 1ms, 2ms);
    ASSERT_TRUE(liquidation);
    EXPECT_EQ(liquidation->instrument_id(), BTC);
    EXPECT_EQ(liquidation->side(), PositionSide::Long);
    EXPECT_EQ(liquidation->price(), Price<>(1012345, 1));
    EXPECT_EQ(liquidation->size(), Quantity<>(25, 3));
    EXPECT_EQ(liquidation->ts_venue(), 1ms);
    EXPECT_EQ(liquidation->ts_local(), 2ms);
}

TEST(LiquidationTest, ALongIsSoldAndAShortBoughtBack) {
    EXPECT_EQ(Liquidation::from(BTC, PositionSide::Long, Price<>(1, 1), Quantity<>(1, 3), 1ms, 2ms)->order_side(), OrderSide::Sell);
    EXPECT_EQ(Liquidation::from(BTC, PositionSide::Short, Price<>(1, 1), Quantity<>(1, 3), 1ms, 2ms)->order_side(), OrderSide::Buy);
}

TEST(LiquidationTest, AFlatSideOrNoSizeIsNone) {
    EXPECT_FALSE(Liquidation::from(BTC, PositionSide::Flat, Price<>(1, 1), Quantity<>(1, 3), 1ms, 2ms));
    EXPECT_FALSE(Liquidation::from(BTC, PositionSide::Long, Price<>(1, 1), Quantity<>(0, 3), 1ms, 2ms));
}
