// EmaCross in a backtest, on a venue of the test's own: what it trades as its averages cross.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <vector>

#include "bar/Bar.h"
#include "bar/BarType.h"
#include "instrument/CryptoPerpetual.h"
#include "instrument/Instruments.h"
#include "sim/backtest/Backtest.h"
#include "strategy/EmaCross.h"
#include "tick/QuoteTick.h"
#include "tick/TradeTick.h"

namespace {
    using scoof::Bar;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using Backtest = scoof::sim::Backtest<QuoteTick, TradeTick, Bar>;
    using namespace std::chrono_literals;

    // A perpetual of no real venue: prices at 0.1, sizes at 0.001.
    const scoof::InstrumentId PERP = *scoof::InstrumentId::from("BTC-PERP.SIM");
    // Its minute bars; a bar refers to its type, which must outlive it.
    const scoof::BarType MINUTE_BARS = *scoof::BarType::from("BTC-PERP.SIM-1-MINUTE-LAST-EXTERNAL");

    scoof::Currency usdt() {
        return *scoof::Currency::from(8, "USDT");
    }

    scoof::Instruments instruments() {
        scoof::Instruments out;
        const auto spec = *scoof::InstrumentSpec::from(PERP, Price<>(1, 1), Quantity<>(1, 3), Quantity<>(1, 3));
        out.add(*scoof::CryptoPerpetual::from(spec, *scoof::Currency::from(8, "BTC"), usdt(), usdt(), false));
        return out;
    }

    // A minute's quote, a tenth either side of `close`, then its bar, closing at `close`.
    void minute(std::vector<Backtest::Data>& out, const int index, const std::int64_t close) {
        const auto at = std::chrono::minutes(index);
        const std::int64_t raw = close * 10;
        out.emplace_back(QuoteTick(PERP, 1, 3, raw - 1, raw + 1, 1000, 1000, at, at));
        out.emplace_back(*Bar::from(MINUTE_BARS, Price<>(raw, 1), Price<>(raw, 1), Price<>(raw, 1), Price<>(raw, 1), Quantity<>(1000, 3), at, at));
    }
}

TEST(EmaCrossTest, HoldsLongAboveAndShortBelowThenClosesOnStopping) {
    Backtest backtest(instruments());
    ASSERT_NE(backtest.add_venue("SIM", {.deposits = {{.currency = usdt(), .amount = scoof::Money<>(100000, 0)}}}), nullptr);

    // Rising, so that the fast average, of 2, is above the slow, of 3, once both are warm at
    // the third bar; then falling, so that it crosses below at the sixth.
    std::vector<Backtest::Data> data;
    const std::vector<std::int64_t> closes{100, 101, 102, 103, 102, 99, 96, 93};
    for (std::size_t i = 0; i < closes.size(); ++i) {
        minute(data, static_cast<int>(i), closes[i]);
    }
    backtest.add_data(std::move(data));
    auto& strategy = backtest.add_strategy(std::make_unique<scoof::robot::EmaCross>(backtest.context(), PERP, Quantity<>(1, 3), "1-MINUTE", 2, 3));
    EXPECT_EQ(static_cast<scoof::robot::EmaCross&>(strategy).bar_type(), "BTC-PERP.SIM-1-MINUTE-LAST-EXTERNAL");

    const auto result = backtest.run();

    // Long 0.001 at the third bar, flipped to short with 0.002 at the sixth, closed on stopping.
    ASSERT_EQ(result.fills.size(), 3u);
    EXPECT_EQ(result.fills[0].side, scoof::OrderSide::Buy);
    EXPECT_EQ(result.fills[0].last_quantity, Quantity<>(1, 3));
    EXPECT_EQ(result.fills[0].ts_event, 2min);
    EXPECT_EQ(result.fills[1].side, scoof::OrderSide::Sell);
    EXPECT_EQ(result.fills[1].last_quantity, Quantity<>(2, 3));
    EXPECT_EQ(result.fills[1].ts_event, 5min);
    EXPECT_EQ(result.fills[2].side, scoof::OrderSide::Buy);
    EXPECT_EQ(result.fills[2].last_quantity, Quantity<>(1, 3));
    ASSERT_EQ(result.positions.size(), 1u);
    EXPECT_EQ(result.positions[0].side(), scoof::PositionSide::Flat);
}

TEST(EmaCrossTest, AnInstrumentNotLoadedIsNotTraded) {
    Backtest backtest(instruments());
    ASSERT_NE(backtest.add_venue("SIM"), nullptr);
    std::vector<Backtest::Data> data;
    for (int i = 0; i < 6; ++i) {
        minute(data, i, 100 + i);
    }
    backtest.add_data(std::move(data));
    backtest.add_strategy(std::make_unique<scoof::robot::EmaCross>(backtest.context(), *scoof::InstrumentId::from("ETH-PERP.SIM"), Quantity<>(1, 3), "1-MINUTE", 2, 3));
    EXPECT_TRUE(backtest.run().fills.empty());
}
