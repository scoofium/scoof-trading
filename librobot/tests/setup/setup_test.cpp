// Tests for the setup the live robot and its backtest share: the strategy's options taken from
// a command line, the plan made of them, and a node set up to run it, here a backtest's on a
// simulated venue, with strategies of the test's own.

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

#include "engine/node/VenueErrc.h"
#include "model/bar/Bar.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Quantity.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "output/report/RecordingReporter.h"
#include "output/report/ReportLevel.h"
#include "robot/backtest/BacktestTypes.h"
#include "robot/setup/OptionErrc.h"
#include "robot/setup/Setup.h"
#include "robot/setup/StrategyFile.h"
#include "robot/setup/StrategyOptions.h"
#include "robot/setup/TradingPlan.h"
#include "robot/strategy/StrategyRegistry.h"
#include "sim/backtest/Backtest.h"
#include "sim/backtest/SimVenue.h"
#include "support/test_strategies.h"

namespace {
    using scoof::Quantity;
    using scoof::robot::OptionErrc;
    using scoof::robot::plan_of;
    using scoof::output::RecordingReporter;
    using scoof::output::ReportLevel;
    using scoof::robot::StrategyOptions;
    using scoof::robot::StrategyRegistry;
    using scoof::robot::test::PERP;
    using scoof::robot::test::two_strategies;
    using scoof::robot::Backtest;
    using scoof::robot::SimVenue;

    // What a strategy file of `json` asks for.
    StrategyOptions asked_by(const std::string_view json) {
        const auto options = scoof::robot::parse_strategy_json(json);
        EXPECT_TRUE(options) << (options ? "" : options.error().detail);
        return options.value_or(StrategyOptions{});
    }
}

TEST(RobotSetupTest, ThePlanIsTheStrategysToSay) {
    const StrategyRegistry registry = two_strategies();
    const auto plan = plan_of({}, PERP, registry);
    ASSERT_TRUE(plan) << plan.error().detail;
    EXPECT_EQ(plan->strategy, registry.first());
    ASSERT_EQ(plan->instruments.size(), 1u);
    EXPECT_EQ(plan->instruments[0].value(), PERP); // the program's, none being asked for
    EXPECT_EQ(*plan->params.find("lots"), "500");  // every option resolved
    EXPECT_EQ(plan->risk.limits.max_position_quantity, Quantity(500, 3));
    EXPECT_FALSE(plan->venue_bars);

    const auto asked = plan_of(asked_by(R"({"params": {"instrument": "BTC-PERP.SIM", "lots": 20, "venue-bars": true}})"), PERP, registry);
    ASSERT_TRUE(asked) << asked.error().detail;
    EXPECT_EQ(asked->instruments[0].value(), "BTC-PERP.SIM");
    EXPECT_EQ(asked->risk.limits.max_order_quantity, Quantity(20, 3));
    EXPECT_TRUE(asked->venue_bars);

    // A strategy that trades nothing needs nothing.
    const auto idle = plan_of({.strategy = "idle"}, PERP, registry);
    ASSERT_TRUE(idle) << idle.error().detail;
    EXPECT_TRUE(idle->instruments.empty());
    EXPECT_FALSE(idle->risk.limits.max_position_quantity);
}

TEST(RobotSetupTest, WhatCannotBeRunIsSaid) {
    const StrategyRegistry registry = two_strategies();
    const auto unknown = plan_of({.strategy = "martingale"}, PERP, registry);
    ASSERT_FALSE(unknown);
    EXPECT_EQ(unknown.error().errc, OptionErrc::invalid_value);
    EXPECT_EQ(unknown.error().detail, "strategy \"martingale\": one of buyandhold, idle");

    // A parameter of another strategy than the one asked for.
    const auto foreign = plan_of(asked_by(R"({"strategy": "idle", "params": {"lots": 5}})"), PERP, registry);
    ASSERT_FALSE(foreign);
    EXPECT_EQ(foreign.error().errc, OptionErrc::conflict);
    EXPECT_EQ(foreign.error().detail, "\"lots\" is no parameter of the strategy idle");

    // One that should be true or false, and is not.
    const auto flag = plan_of(asked_by(R"({"params": {"venue-bars": "yes"}})"), PERP, registry);
    ASSERT_FALSE(flag);
    EXPECT_EQ(flag.error().errc, OptionErrc::invalid_value);
    EXPECT_EQ(flag.error().detail, "\"venue-bars\": yes is neither true nor false");

    // What the strategy itself refuses, in its own words.
    EXPECT_EQ(plan_of(asked_by(R"({"params": {"lots": 0}})"), PERP, registry).error().detail, "\"lots\": 0 is not 1 to 5000");
    EXPECT_EQ(plan_of({}, "", registry).error().detail, " is no instrument id"); // no instrument given, and the program has none
    EXPECT_EQ(plan_of({}, PERP, StrategyRegistry()).error().errc, OptionErrc::invalid_value); // no strategy at all
}

TEST(RobotSetupTest, ANodeSetUpRunsThePlansStrategyWithinItsLimits) {
    const StrategyRegistry registry = two_strategies();
    const auto plan = plan_of(asked_by(R"({"params": {"label": "mine"}})"), PERP, registry);
    ASSERT_TRUE(plan) << plan.error().detail;

    RecordingReporter said;
    Backtest backtest(scoof::robot::test::perp_alone(), {.risk = plan->risk});
    SimVenue venue(backtest, "BINANCE");
    ASSERT_TRUE(scoof::robot::set_up(backtest.node(), venue, *plan, said));
    ASSERT_NE(venue.exchange(), nullptr);
    backtest.add_data(scoof::robot::test::trades_of(plan->instruments[0], 3));
    const auto result = backtest.run();

    ASSERT_EQ(result.fills.size(), 1u);
    EXPECT_EQ(result.fills[0].last_quantity, Quantity(500, 3));
    ASSERT_TRUE(result.risk);
    EXPECT_EQ(result.risk->denied, 0u);
    // It spoke to the reporter it was set up with.
    EXPECT_EQ(said.lines(ReportLevel::info), std::vector<std::string>{"mine: buying 0.500"});
    EXPECT_EQ(said.lines(ReportLevel::detail).size(), 3u);
}

TEST(RobotSetupTest, AVenueThatRefusesIsSaidAndNoStrategyAdded) {
    const StrategyRegistry registry = two_strategies();
    const auto plan = plan_of({}, PERP, registry);
    ASSERT_TRUE(plan);
    RecordingReporter said;
    Backtest backtest(scoof::robot::test::perp_alone());
    SimVenue elsewhere(backtest, "OKX");
    const auto refused = scoof::robot::set_up(backtest.node(), elsewhere, *plan, said);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, scoof::VenueErrc::unknown_instrument); // the venue's own error, passed on
    backtest.add_data(scoof::robot::test::trades_of(plan->instruments[0], 3));
    EXPECT_TRUE(backtest.run().fills.empty());
    EXPECT_TRUE(said.lines().empty());
}

TEST(TradingPlanTest, NamesWhatItTrades) {
    scoof::robot::TradingPlan plan;
    EXPECT_EQ(plan.traded(), "no instrument");
    plan.instruments = {*scoof::InstrumentId::from(PERP), *scoof::InstrumentId::from("BTCUSDT-PERP.BINANCE")};
    EXPECT_EQ(plan.traded(), "SOLUSDT-PERP.BINANCE, BTCUSDT-PERP.BINANCE");
}
