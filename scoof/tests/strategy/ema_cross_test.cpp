// EmaCross in a backtest, on a venue of the test's own: what it trades as its averages cross.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <vector>

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instruments.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "robot/backtest/BacktestTypes.h"
#include "robot/report/RecordingReporter.h"
#include "robot/report/ReportLevel.h"
#include "scoof/strategy/EmaCross.h"
#include "sim/backtest/Backtest.h"

namespace {
    using scoof::Bar;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::robot::RecordingReporter;
    using scoof::robot::ReportLevel;
    using Backtest = scoof::robot::Backtest;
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
        out.add(*scoof::CryptoPerpetual::from(spec, *scoof::Currency::from(8, "BTC"), usdt(), usdt()));
        return out;
    }

    // A minute's quote, a tenth either side of `close`, then its bar, closing at `close`.
    void minute(std::vector<Backtest::Data>& out, const int index, const std::int64_t close) {
        const auto at = std::chrono::minutes(index);
        const std::int64_t raw = close * 10;
        out.emplace_back(QuoteTick::from(PERP, scoof::Price<>(raw - 1, 1), scoof::Price<>(raw + 1, 1), scoof::Quantity<>(1000, 3), scoof::Quantity<>(1000, 3), at, at).value());
        out.emplace_back(*Bar::from(MINUTE_BARS, Price<>(raw, 1), Price<>(raw, 1), Price<>(raw, 1), Price<>(raw, 1), Quantity<>(1000, 3), at, at));
    }
}

TEST(EmaCrossTest, HoldsLongAboveAndShortBelowThenClosesOnStopping) {
    RecordingReporter said;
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
    auto& strategy = backtest.add_strategy(std::make_unique<scoof::strategies::EmaCross>(backtest.context(), said, PERP, Quantity<>(1, 3), "1-MINUTE", 2, 3));
    EXPECT_EQ(static_cast<scoof::strategies::EmaCross&>(strategy).bar_type(), "BTC-PERP.SIM-1-MINUTE-LAST-EXTERNAL");

    const auto result = backtest.run();

    // Long 0.001 at the third bar, flipped to short with 0.002 at the sixth, closed on stopping.
    ASSERT_EQ(result.fills.size(), 3u);
    EXPECT_EQ(result.fills[0].side, scoof::OrderSide::Buy);
    EXPECT_EQ(result.fills[0].last_quantity, Quantity<>(1, 3));
    EXPECT_EQ(result.fills[0].ts_venue, 2min);
    EXPECT_EQ(result.fills[1].side, scoof::OrderSide::Sell);
    EXPECT_EQ(result.fills[1].last_quantity, Quantity<>(2, 3));
    EXPECT_EQ(result.fills[1].ts_venue, 5min);
    EXPECT_EQ(result.fills[2].side, scoof::OrderSide::Buy);
    EXPECT_EQ(result.fills[2].last_quantity, Quantity<>(1, 3));
    ASSERT_EQ(result.positions.size(), 1u);
    EXPECT_EQ(result.positions[0].side(), scoof::PositionSide::Flat);

    // A detail for each bar once both averages are warm, the third on: six of the eight. What
    // it trades, and that it closes on stopping, is information; nothing went wrong.
    EXPECT_EQ(said.lines(ReportLevel::detail).size(), 6u);
    EXPECT_TRUE(said.said(ReportLevel::info, "buy 0.001 to go long"));
    EXPECT_TRUE(said.said(ReportLevel::info, "sell 0.002 to go short"));
    EXPECT_TRUE(said.said(ReportLevel::info, "stopping: 0 orders canceled, closing short 0.001"));
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}

TEST(EmaCrossTest, AnInstrumentNotLoadedIsNotTraded) {
    RecordingReporter said;
    Backtest backtest(instruments());
    ASSERT_NE(backtest.add_venue("SIM"), nullptr);
    std::vector<Backtest::Data> data;
    for (int i = 0; i < 6; ++i) {
        minute(data, i, 100 + i);
    }
    backtest.add_data(std::move(data));
    backtest.add_strategy(std::make_unique<scoof::strategies::EmaCross>(backtest.context(), said, *scoof::InstrumentId::from("ETH-PERP.SIM"), Quantity<>(1, 3), "1-MINUTE", 2, 3));
    EXPECT_TRUE(backtest.run().fills.empty());
    // It says why it does not trade, and nothing of bars it never took.
    EXPECT_TRUE(said.said(ReportLevel::error, "ETH-PERP.SIM: not loaded"));
    EXPECT_TRUE(said.lines(ReportLevel::detail).empty());
}

TEST(EmaCrossTest, OnAPairItIsLongOrFlatAsASpotAccountIs) {
    // A pair of no real venue, as the perpetual above: its minute bars, and dollars to buy with.
    const scoof::InstrumentId pair = *scoof::InstrumentId::from("BTC-USDT.SIM");
    static const scoof::BarType pair_bars = *scoof::BarType::from("BTC-USDT.SIM-1-MINUTE-LAST-EXTERNAL");
    scoof::Instruments traded;
    const auto spec = *scoof::InstrumentSpec::from(pair, Price<>(1, 1), Quantity<>(1, 3), Quantity<>(1, 3));
    traded.add(*scoof::CurrencyPair::from(spec, *scoof::Currency::from(8, "BTC"), usdt()));

    RecordingReporter said;
    Backtest backtest(std::move(traded));
    ASSERT_NE(backtest.add_venue("SIM", {.deposits = {{.currency = usdt(), .amount = scoof::Money<>(100000, 0)}}}), nullptr);
    std::vector<Backtest::Data> data;
    const std::vector<std::int64_t> closes{100, 101, 102, 103, 102, 99, 96, 93};
    for (std::size_t i = 0; i < closes.size(); ++i) {
        const auto at = std::chrono::minutes(i);
        const std::int64_t raw = closes[i] * 10;
        data.emplace_back(QuoteTick::from(pair, scoof::Price<>(raw - 1, 1), scoof::Price<>(raw + 1, 1), scoof::Quantity<>(1000, 3), scoof::Quantity<>(1000, 3), at, at).value());
        data.emplace_back(*Bar::from(pair_bars, Price<>(raw, 1), Price<>(raw, 1), Price<>(raw, 1), Price<>(raw, 1), Quantity<>(1000, 3), at, at));
    }
    backtest.add_data(std::move(data));
    backtest.add_strategy(std::make_unique<scoof::strategies::EmaCross>(backtest.context(), said, pair, Quantity<>(1, 3), "1-MINUTE", 2, 3));

    const auto result = backtest.run();

    // Long 0.001 at the third bar; where the perpetual went short at the sixth, the pair is sold, and stays flat.
    ASSERT_EQ(result.fills.size(), 2u);
    EXPECT_EQ(result.fills[0].side, scoof::OrderSide::Buy);
    EXPECT_EQ(result.fills[1].side, scoof::OrderSide::Sell);
    EXPECT_EQ(result.fills[1].last_quantity, Quantity<>(1, 3));
    EXPECT_EQ(result.fills[1].ts_venue, 5min);
    EXPECT_TRUE(said.said(ReportLevel::info, "BTC-USDT.SIM is a pair, which is not sold short: holding none instead"));
    EXPECT_TRUE(said.said(ReportLevel::info, "stopping: 0 orders canceled, flat"));
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}
