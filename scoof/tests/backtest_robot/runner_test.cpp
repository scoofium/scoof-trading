// Tests for the backtest's run and its report, on data of the test's own: what came of a plan,
// and what is said of it, with nothing printed.

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "model/bar/Bar.h"
#include "model/domain/Currency.h"
#include "model/domain/Money.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "scoof/backtest_robot/BacktestRunner.h"
#include "scoof/report/RecordingReporter.h"
#include "scoof/report/ReportLevel.h"
#include "scoof/robot/Setup.h"
#include "scoof/robot/StrategyOptions.h"
#include "sim/data/VectorSource.h"
#include "sim/exchange/SimulatedExchangeConfig.h"

namespace {
    using scoof::Money;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::robot::BacktestData;
    using scoof::robot::RecordingReporter;
    using scoof::robot::ReportLevel;
    using scoof::robot::StrategyOptions;
    using namespace std::chrono_literals;

    constexpr std::string_view PERP = "SOLUSDT-PERP.BINANCE";

    // A trade of PERP a minute, at each of `prices`, in cents: a bar of its own each.
    std::vector<std::unique_ptr<BacktestData>> a_trade_a_minute(const std::vector<std::int64_t>& prices) {
        std::vector<BacktestData::Data> trades;
        for (std::size_t i = 0; i < prices.size(); ++i) {
            const auto at = std::chrono::minutes(i) + 1s;
            trades.emplace_back(*scoof::TradeTick::from(*scoof::InstrumentId::from(PERP), Price<>(prices[i], 2), Quantity<>(1000, 3), scoof::AggressorSide::Buyer,
                                                        std::to_string(i), at, at));
        }
        std::vector<std::unique_ptr<BacktestData>> data;
        data.push_back(std::make_unique<scoof::sim::VectorSource<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>>(std::move(trades)));
        return data;
    }

    // EmaCross of 0.5 with periods 2 and 3, as the options ask for it.
    StrategyOptions crossing() {
        StrategyOptions options{.qty = "0.5"};
        options.params.set("fast", "2");
        options.params.set("slow", "3");
        return options;
    }

    // 1000 USDT to trade with.
    scoof::sim::Deposit thousand() {
        return {.currency = *scoof::Currency::from(8, "USDT"), .amount = Money<>(1000, 0)};
    }

    // Rising, so that the fast average is above the slow once both are warm; then falling.
    const std::vector<std::int64_t> RISE_AND_FALL{10000, 10100, 10200, 10300, 10200, 9900, 9600, 9300, 9000};
}

TEST(BacktestRunnerTest, RunsAPlanOverDataOnASimulatedVenue) {
    const auto plan = scoof::robot::plan_of(crossing(), PERP);
    ASSERT_TRUE(plan) << plan.error().detail;
    auto instruments = scoof::robot::backtest_instruments(*plan, {});
    ASSERT_TRUE(instruments) << instruments.error().detail;

    RecordingReporter said;
    const auto result = scoof::robot::run_plan(*plan, std::move(*instruments), {.fees = {.taker_ppm = 1000}, .deposits = {thousand()}}, a_trade_a_minute(RISE_AND_FALL), said);
    ASSERT_TRUE(result) << result.error().detail;

    // Long, flipped to short, closed on stopping, within the plan's limits.
    EXPECT_EQ(result->items, RISE_AND_FALL.size());
    ASSERT_EQ(result->fills.size(), 3u);
    ASSERT_TRUE(result->risk);
    EXPECT_EQ(result->risk->denied, 0u);
    ASSERT_EQ(result->venues.size(), 1u);
    EXPECT_EQ(result->venues[0].venue, "BINANCE");

    // The strategy's bars are details; nothing was printed, all of it is here.
    EXPECT_FALSE(said.lines(ReportLevel::detail).empty());
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}

TEST(BacktestRunnerTest, AnInstrumentThatIsNotThereIsRefused) {
    const auto plan = scoof::robot::plan_of(crossing(), PERP);
    ASSERT_TRUE(plan);
    RecordingReporter said;
    const auto refused = scoof::robot::run_plan(*plan, scoof::Instruments{}, {}, a_trade_a_minute(RISE_AND_FALL), said);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, scoof::VenueErrc::unknown_instrument);
}

TEST(BacktestRunnerTest, TheReportSaysWhatCameOfIt) {
    const auto plan = scoof::robot::plan_of(crossing(), PERP);
    ASSERT_TRUE(plan);
    auto instruments = scoof::robot::backtest_instruments(*plan, {});
    ASSERT_TRUE(instruments);
    RecordingReporter quiet;
    const auto result = scoof::robot::run_plan(*plan, std::move(*instruments), {.deposits = {thousand()}}, a_trade_a_minute(RISE_AND_FALL), quiet);
    ASSERT_TRUE(result);

    RecordingReporter said;
    scoof::robot::report(*result, *plan, said);
    const std::vector<std::string> lines = said.lines(ReportLevel::info);
    EXPECT_EQ(lines.size(), said.lines().size()); // all of it information
    ASSERT_GE(lines.size(), 5u);
    EXPECT_EQ(lines[0], "backtest of SOLUSDT-PERP.BINANCE: 9 items replayed, 1970-01-01 00:00:01 to 1970-01-01 00:08:01");
    EXPECT_EQ(lines[1], "orders: 3 submitted, 3 fills");
    EXPECT_EQ(lines[2], "risk: 3 checked, 0 denied");
    EXPECT_TRUE(said.said(ReportLevel::info, "position SOLUSDT-PERP.BINANCE: flat"));
    EXPECT_TRUE(said.said(ReportLevel::info, "BINANCE: 3 orders, 0 rejected, 3 fills"));
    EXPECT_TRUE(said.said(ReportLevel::info, "USDT after fees, max drawdown"));
}
