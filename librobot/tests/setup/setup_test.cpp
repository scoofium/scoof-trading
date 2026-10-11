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
#include "model/domain/Quantity.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "robot/report/RecordingReporter.h"
#include "robot/report/ReportLevel.h"
#include "robot/setup/OptionErrc.h"
#include "robot/setup/Setup.h"
#include "robot/setup/StrategyOptions.h"
#include "robot/strategy/StrategyRegistry.h"
#include "sim/backtest/Backtest.h"
#include "sim/backtest/SimVenue.h"
#include "support/test_strategies.h"

namespace {
    using scoof::Quantity;
    using scoof::robot::OptionErrc;
    using scoof::robot::plan_of;
    using scoof::robot::RecordingReporter;
    using scoof::robot::ReportLevel;
    using scoof::robot::StrategyOptions;
    using scoof::robot::StrategyRegistry;
    using scoof::robot::take_strategy_option;
    using scoof::robot::test::PERP;
    using scoof::robot::test::two_strategies;
    using Backtest = scoof::sim::Backtest<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;
    using SimVenue = scoof::sim::SimVenue<scoof::QuoteTick, scoof::TradeTick, scoof::Bar>;

    // The options of `args`, every one of which must be a strategy's.
    template<std::size_t N>
    StrategyOptions taken(const std::array<std::string_view, N>& args, const StrategyRegistry& registry) {
        StrategyOptions options;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const auto took = take_strategy_option(args, i, options, registry);
            EXPECT_TRUE(took && *took) << args[i];
        }
        return options;
    }
}

TEST(StrategyOptionsTest, TakesTheStrategyAndAnyStrategysOptions) {
    const StrategyRegistry registry = two_strategies();
    const StrategyOptions options = taken(std::to_array<std::string_view>({"--lots", "20", "--strategy", "buyandhold", "--venue-bars", "--pause", "3"}), registry);
    EXPECT_EQ(options.strategy, "buyandhold");
    EXPECT_EQ(*options.params.find("lots"), "20");
    EXPECT_EQ(*options.params.find("venue-bars"), "true"); // a flag takes no value
    EXPECT_EQ(*options.params.find("pause"), "3");         // another strategy's: told when the plan is made
    EXPECT_EQ(options.params.find("label"), nullptr);      // not given
}

TEST(StrategyOptionsTest, LeavesWhatIsNoStrategysAndSaysAValueMissing) {
    const StrategyRegistry registry = two_strategies();
    StrategyOptions options;
    const std::array<std::string_view, 2> other{"--venue", "bybit"};
    std::size_t i = 0;
    const auto left = take_strategy_option(other, i, options, registry);
    ASSERT_TRUE(left);
    EXPECT_FALSE(*left);
    EXPECT_EQ(i, 0u); // nothing taken

    const std::array<std::string_view, 1> missing{"--lots"};
    i = 0;
    const auto refused = take_strategy_option(missing, i, options, registry);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, OptionErrc::missing_value);
    EXPECT_EQ(refused.error().detail, "--lots needs a value");
}

TEST(RobotSetupTest, ThePlanIsTheStrategysToSay) {
    const StrategyRegistry registry = two_strategies();
    const auto plan = plan_of({}, PERP, registry);
    ASSERT_TRUE(plan) << plan.error().detail;
    EXPECT_EQ(plan->strategy, registry.first());
    ASSERT_EQ(plan->instruments.size(), 1u);
    EXPECT_EQ(plan->instruments[0].value(), PERP); // the program's, none being asked for
    EXPECT_EQ(*plan->params.find("lots"), "500");  // every option resolved
    EXPECT_EQ(plan->risk.limits.max_position_quantity, Quantity<>(500, 3));
    EXPECT_FALSE(plan->venue_bars);

    const auto asked = plan_of(taken(std::to_array<std::string_view>({"--instrument", "BTC-PERP.SIM", "--lots", "20", "--venue-bars"}), registry), PERP, registry);
    ASSERT_TRUE(asked) << asked.error().detail;
    EXPECT_EQ(asked->instruments[0].value(), "BTC-PERP.SIM");
    EXPECT_EQ(asked->risk.limits.max_order_quantity, Quantity<>(20, 3));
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
    EXPECT_EQ(unknown.error().detail, "--strategy martingale: one of buyandhold, idle");

    // An option of another strategy than the one asked for.
    const auto foreign = plan_of(taken(std::to_array<std::string_view>({"--strategy", "idle", "--lots", "5"}), registry), PERP, registry);
    ASSERT_FALSE(foreign);
    EXPECT_EQ(foreign.error().errc, OptionErrc::conflict);
    EXPECT_EQ(foreign.error().detail, "--lots is no option of the strategy idle");

    // What the strategy itself refuses, in its own words.
    EXPECT_EQ(plan_of(taken(std::to_array<std::string_view>({"--lots", "0"}), registry), PERP, registry).error().detail, "--lots 0: 1 to 5000");
    EXPECT_EQ(plan_of({}, "", registry).error().detail, " is no instrument id"); // no instrument given, and the program has none
    EXPECT_EQ(plan_of({}, PERP, StrategyRegistry()).error().errc, OptionErrc::invalid_value); // no strategy at all
}

TEST(RobotSetupTest, ANodeSetUpRunsThePlansStrategyWithinItsLimits) {
    const StrategyRegistry registry = two_strategies();
    const auto plan = plan_of(taken(std::to_array<std::string_view>({"--label", "mine"}), registry), PERP, registry);
    ASSERT_TRUE(plan) << plan.error().detail;

    RecordingReporter said;
    Backtest backtest(scoof::robot::test::perp_alone(), {.risk = plan->risk});
    SimVenue venue(backtest, "BINANCE");
    ASSERT_TRUE(scoof::robot::set_up(backtest.node(), venue, *plan, said));
    ASSERT_NE(venue.exchange(), nullptr);
    backtest.add_data(scoof::robot::test::trades_of(plan->instruments[0], 3));
    const auto result = backtest.run();

    ASSERT_EQ(result.fills.size(), 1u);
    EXPECT_EQ(result.fills[0].last_quantity, Quantity<>(500, 3));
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
