// Tests for the backtest's run and its report, on data and strategies of the test's own: what
// came of a plan, and what is said of it, with nothing printed.

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/node/VenueErrc.h"
#include "model/bar/Bar.h"
#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Quantity.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "robot/backtest/BacktestRunner.h"
#include "robot/report/RecordingReporter.h"
#include "robot/report/ReportLevel.h"
#include "robot/setup/Setup.h"
#include "robot/setup/StrategyOptions.h"
#include "robot/setup/TradingPlan.h"
#include "robot/strategy/StrategyRegistry.h"
#include "sim/data/VectorSource.h"
#include "sim/exchange/Deposit.h"
#include "support/test_strategies.h"

namespace {
    using scoof::Money;
    using scoof::Quantity;
    using scoof::robot::BacktestData;
    using scoof::robot::RecordingReporter;
    using scoof::robot::ReportLevel;
    using scoof::robot::StrategyOptions;
    using scoof::robot::StrategyRegistry;
    using scoof::robot::TradingPlan;
    using scoof::robot::test::PERP;
    using scoof::robot::test::perp_alone;

    // Five trades of PERP to replay.
    std::vector<std::unique_ptr<BacktestData>> five_trades() {
        std::vector<std::unique_ptr<BacktestData>> data;
        data.push_back(std::make_unique<scoof::sim::VectorSource<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>>(
            scoof::robot::test::trades_of(*scoof::InstrumentId::from(PERP), 5)));
        return data;
    }

    // 1000 USDT to trade with.
    scoof::sim::Deposit thousand() {
        return {.currency = *scoof::Currency::from(8, "USDT"), .amount = Money<>(1000, 0)};
    }

    const StrategyRegistry& registry() {
        static const StrategyRegistry made = scoof::robot::test::two_strategies();
        return made;
    }

    // The plan of the default strategy with `options` of its own set, as name and value.
    TradingPlan plan_with(const std::vector<std::pair<std::string_view, std::string_view>>& own = {}, const std::string_view strategy = "buyandhold") {
        StrategyOptions options{.strategy = std::string(strategy)};
        for (const auto& [name, value]: own) {
            options.params.set(name, value);
        }
        const auto plan = scoof::robot::plan_of(options, PERP, registry());
        EXPECT_TRUE(plan) << (plan ? "" : plan.error().detail);
        return plan.value_or(TradingPlan{});
    }
}

TEST(BacktestRunnerTest, RunsAPlanOverDataOnASimulatedVenue) {
    const TradingPlan plan = plan_with();
    RecordingReporter said;
    const auto result = scoof::robot::run_plan(plan, perp_alone(), {.fees = {.taker_ppm = 1000}, .deposits = {thousand()}}, five_trades(), said);
    ASSERT_TRUE(result) << result.error().detail;

    EXPECT_EQ(result->items, 5u);
    ASSERT_EQ(result->fills.size(), 1u);
    EXPECT_EQ(result->fills[0].last_quantity, Quantity<>(500, 3));
    ASSERT_TRUE(result->risk); // the plan's limits were the node's
    EXPECT_EQ(result->risk->denied, 0u);
    ASSERT_EQ(result->venues.size(), 1u);
    EXPECT_EQ(result->venues[0].venue, "BINANCE"); // the instrument's
    EXPECT_LT(result->venues[0].balances.at("USDT"), Money<>(100000000000, 8)); // the fee was charged

    // Nothing was printed: what the strategy said is all here, a detail a trade.
    EXPECT_EQ(said.lines(ReportLevel::detail).size(), 5u);
    EXPECT_EQ(said.lines(ReportLevel::info), std::vector<std::string>{"hold: buying 0.500"});
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}

TEST(BacktestRunnerTest, ThePlansLimitsHoldTheStrategy) {
    // It asks for limits of its size, and then buys just that: within them.
    TradingPlan plan = plan_with({{"lots", "100"}});
    RecordingReporter said;
    const auto within = scoof::robot::run_plan(plan, perp_alone(), {.deposits = {thousand()}}, five_trades(), said);
    ASSERT_TRUE(within);
    EXPECT_EQ(within->fills.size(), 1u);

    // Held tighter than it trades, its order is denied.
    plan.risk.limits.max_order_quantity = Quantity<>(50, 3);
    const auto beyond = scoof::robot::run_plan(plan, perp_alone(), {.deposits = {thousand()}}, five_trades(), said);
    ASSERT_TRUE(beyond);
    EXPECT_TRUE(beyond->fills.empty());
    ASSERT_TRUE(beyond->risk);
    EXPECT_EQ(beyond->risk->denied, 1u);
    EXPECT_TRUE(said.said(ReportLevel::error, "the order was not submitted"));
}

TEST(BacktestRunnerTest, APlanABacktestCannotRunIsRefused) {
    RecordingReporter said;
    // An instrument that is not among the backtest's.
    const auto unknown = scoof::robot::run_plan(plan_with(), scoof::Instruments{}, {}, five_trades(), said);
    ASSERT_FALSE(unknown);
    EXPECT_EQ(unknown.error().errc, scoof::VenueErrc::unknown_instrument);

    // The venue's bars, which a backtest of ticks has not.
    const auto bars = scoof::robot::run_plan(plan_with({{"venue-bars", "true"}}), perp_alone(), {}, five_trades(), said);
    ASSERT_FALSE(bars);
    EXPECT_EQ(bars.error().errc, scoof::VenueErrc::unsupported);

    // No instrument at all: there is no venue to simulate.
    const auto none = scoof::robot::run_plan(plan_with({}, "idle"), perp_alone(), {}, five_trades(), said);
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().errc, scoof::VenueErrc::unknown_instrument);
}

TEST(BacktestRunnerTest, TheReportSaysWhatCameOfIt) {
    const TradingPlan plan = plan_with();
    RecordingReporter quiet;
    const auto result = scoof::robot::run_plan(plan, perp_alone(), {.deposits = {thousand()}}, five_trades(), quiet);
    ASSERT_TRUE(result);

    RecordingReporter said;
    scoof::robot::report(*result, plan, said);
    const std::vector<std::string> lines = said.lines(ReportLevel::info);
    EXPECT_EQ(lines.size(), said.lines().size()); // all of it information
    ASSERT_GE(lines.size(), 5u);
    EXPECT_EQ(lines[0], "backtest of SOLUSDT-PERP.BINANCE: 5 items replayed, 1970-01-01 00:00:01 to 1970-01-01 00:00:05");
    EXPECT_EQ(lines[1], "orders: 1 submitted, 1 fills");
    EXPECT_EQ(lines[2], "risk: 1 checked, 0 denied");
    EXPECT_TRUE(said.said(ReportLevel::info, "position SOLUSDT-PERP.BINANCE: long 0.500"));
    EXPECT_TRUE(said.said(ReportLevel::info, "BINANCE: 1 orders, 0 rejected, 1 fills"));
    EXPECT_TRUE(said.said(ReportLevel::info, "USDT after fees, max drawdown"));
}
