// Tests for LiquidationFlow: that it tells how much of each side was liquidated within its
// window, as the window moves on, whatever the order the liquidations came in.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>

#include "engine/indicator/LiquidationFlow.h"
#include "engine/indicator/LiquidationFlowValue.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/liquidation/Liquidation.h"
#include "model/position/PositionSide.h"

namespace {
    using scoof::Liquidation;
    using scoof::PositionSide;
    using scoof::indicator::LiquidationFlow;
    using scoof::indicator::LiquidationFlowValue;
    using namespace std::chrono_literals;

    const auto BTC = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT");

    // A liquidation of `thousandths` of a position of `side`, at `ts`.
    Liquidation liquidated(const PositionSide side, const std::uint64_t thousandths, const std::chrono::milliseconds ts) {
        return *Liquidation::from(BTC, side, scoof::Price<>(1000000, 1), scoof::Quantity<>(thousandths, 3), ts, ts);
    }
}

TEST(LiquidationFlowTest, NothingLiquidatedIsAValueToo) {
    const LiquidationFlow flow(10s);
    EXPECT_TRUE(flow.ready());
    EXPECT_EQ(flow.value(), LiquidationFlowValue{});
    EXPECT_EQ(flow.window(), 10s);
}

TEST(LiquidationFlowTest, EachSideIsSummedWithinTheWindow) {
    LiquidationFlow flow(10s);
    flow.update(liquidated(PositionSide::Long, 500, 1s));
    flow.update(liquidated(PositionSide::Long, 250, 2s));
    flow.update(liquidated(PositionSide::Short, 100, 3s));
    EXPECT_DOUBLE_EQ(flow.value().longs, 0.75);
    EXPECT_EQ(flow.value().long_count, 2u);
    EXPECT_DOUBLE_EQ(flow.value().shorts, 0.1);
    EXPECT_EQ(flow.value().short_count, 1u);

    // Ten seconds on from the second, the first has gone; then all but the last.
    flow.expire(scoof::VenueTime(12s));
    EXPECT_DOUBLE_EQ(flow.value().longs, 0.25);
    EXPECT_EQ(flow.value().long_count, 1u);
    flow.expire(scoof::VenueTime(13s));
    EXPECT_EQ(flow.value().long_count, 0u);
    EXPECT_EQ(flow.value().longs, 0.0); // exactly, once none is left
    EXPECT_EQ(flow.value().short_count, 1u);
}

TEST(LiquidationFlowTest, ALiquidationPushedLateTakesItsPlace) {
    LiquidationFlow flow(10s);
    flow.update(liquidated(PositionSide::Long, 100, 5s));
    flow.update(liquidated(PositionSide::Long, 200, 4s)); // earlier than the one before
    EXPECT_EQ(flow.value().long_count, 2u);
    flow.expire(scoof::VenueTime(14500ms)); // past the late one's window, not the first's
    EXPECT_EQ(flow.value().long_count, 1u);
    EXPECT_DOUBLE_EQ(flow.value().longs, 0.1);
}

TEST(LiquidationFlowTest, PastItsCapacityTheOldestGoEarly) {
    LiquidationFlow flow(1h, 2);
    flow.update(liquidated(PositionSide::Short, 100, 1s));
    flow.update(liquidated(PositionSide::Short, 200, 2s));
    flow.update(liquidated(PositionSide::Short, 300, 3s));
    EXPECT_EQ(flow.value().short_count, 2u);
    EXPECT_DOUBLE_EQ(flow.value().shorts, 0.5);
}

TEST(LiquidationFlowTest, ResetStartsOver) {
    LiquidationFlow flow(10s);
    flow.update(liquidated(PositionSide::Long, 100, 1s));
    flow.reset();
    EXPECT_EQ(flow.value(), LiquidationFlowValue{});
}
