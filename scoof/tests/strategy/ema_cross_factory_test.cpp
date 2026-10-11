// EmaCross as the robot offers it: its options, what it asks to be run with, and a run of it
// through the robot's own plan and backtest, as scoof_backtest makes it.

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "model/bar/Bar.h"
#include "model/domain/Currency.h"
#include "model/domain/Money.h"
#include "model/domain/Quantity.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "robot/backtest/BacktestRunner.h"
#include "robot/report/RecordingReporter.h"
#include "robot/report/ReportLevel.h"
#include "robot/setup/OptionErrc.h"
#include "robot/setup/Setup.h"
#include "robot/setup/StrategyFile.h"
#include "robot/setup/StrategyOptions.h"
#include "robot/strategy/StrategyRegistry.h"
#include "scoof/strategy/BuiltinStrategies.h"
#include "scoof/strategy/EmaCross.h"
#include "robot/backtest/BacktestTypes.h"

namespace {
    using scoof::Money;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::robot::BacktestData;
    using scoof::robot::OptionErrc;
    using scoof::robot::RecordingReporter;
    using scoof::robot::ReportLevel;
    using scoof::robot::StrategyOptions;
    using scoof::robot::StrategyRegistry;
    using scoof::strategies::builtin_strategies;
    using namespace std::chrono_literals;

    constexpr std::string_view PERP = "SOLUSDT-PERP.BINANCE";

    // The strategy's options `own` give, as name and value.
    StrategyOptions options_of(const std::vector<std::pair<std::string_view, std::string_view>>& own) {
        StrategyOptions options;
        for (const auto& [name, value]: own) {
            options.params.set(name, value);
        }
        return options;
    }

    auto plan_of(const std::vector<std::pair<std::string_view, std::string_view>>& own = {}) {
        return scoof::robot::plan_of(options_of(own), PERP, builtin_strategies());
    }

    // A trade of PERP a minute, at each of `prices`, in cents: a bar of its own each.
    std::vector<std::unique_ptr<BacktestData>> a_trade_a_minute(const std::vector<std::int64_t>& prices) {
        std::vector<BacktestData::Data> trades;
        for (std::size_t i = 0; i < prices.size(); ++i) {
            const auto at = std::chrono::minutes(i) + 1s;
            trades.emplace_back(*scoof::TradeTick::from(*scoof::InstrumentId::from(PERP), Price<>(prices[i], 2), Quantity<>(1000, 3), scoof::AggressorSide::Buyer,
                                                        std::to_string(i), at, at));
        }
        std::vector<std::unique_ptr<BacktestData>> data;
        data.push_back(std::make_unique<scoof::robot::BacktestItems>(std::move(trades)));
        return data;
    }
}

TEST(EmaCrossFactoryTest, TheRobotComesWithItFirst) {
    const StrategyRegistry& builtin = builtin_strategies();
    ASSERT_NE(builtin.first(), nullptr);
    EXPECT_EQ(builtin.first()->name, "emacross");
    for (const std::string_view option: {"instrument", "qty", "bars", "venue-bars", "fast", "slow"}) {
        EXPECT_NE(builtin.first()->param(option), nullptr) << option;
    }
    EXPECT_TRUE(builtin.first()->param("venue-bars")->flag);
    EXPECT_TRUE(builtin.first()->param("instrument")->instrument);
}

TEST(EmaCrossFactoryTest, ItsParametersReachItFromAStrategyFile) {
    const auto options = scoof::robot::parse_strategy_json(R"({
        "strategy": "emacross",
        "params": {"instrument": "ETH-USDT-SWAP.OKX", "qty": 0.01, "fast": 5, "slow": 30, "bars": "5-MINUTE", "venue-bars": true}
    })");
    ASSERT_TRUE(options) << options.error().detail;
    const auto plan = scoof::robot::plan_of(*options, "BTCUSDT-LINEAR.BYBIT", builtin_strategies());
    ASSERT_TRUE(plan) << plan.error().detail;
    ASSERT_EQ(plan->instruments.size(), 1u);
    EXPECT_EQ(plan->instruments[0].value(), "ETH-USDT-SWAP.OKX");
    EXPECT_EQ(*plan->params.find("fast"), "5");
    EXPECT_EQ(*plan->params.find("bars"), "5-MINUTE");
    EXPECT_TRUE(plan->venue_bars);
    // The size as it was written: a hundredth, at two decimals.
    EXPECT_EQ(plan->risk.limits.max_position_quantity, Quantity<>(1, 2));
}

TEST(BuiltinStrategiesTest, TheStrategyFilesShippedAreOnesTheRobotRuns) {
    for (const std::string_view file: {"emacross", "absorption"}) {
        const std::string_view name = file;
        const auto options = scoof::robot::read_strategy_file(std::filesystem::path(SCOOF_CONFIG_DIR) / std::format("{}.json", file));
        ASSERT_TRUE(options) << options.error().detail;
        EXPECT_EQ(options->strategy, name);
        const auto plan = scoof::robot::plan_of(*options, PERP, builtin_strategies());
        ASSERT_TRUE(plan) << file << ": " << plan.error().detail;
        EXPECT_EQ(plan->strategy, builtin_strategies().find(name));
    }
}

TEST(EmaCrossFactoryTest, ItAsksForTheProgramsInstrumentAndLimitsOfItsSize) {
    const auto plan = plan_of();
    ASSERT_TRUE(plan) << plan.error().detail;
    ASSERT_EQ(plan->instruments.size(), 1u);
    EXPECT_EQ(plan->instruments[0].value(), PERP);
    EXPECT_EQ(*plan->params.find("qty"), "0.001");
    EXPECT_EQ(*plan->params.find("fast"), "9");
    EXPECT_EQ(*plan->params.find("slow"), "21");
    EXPECT_FALSE(plan->venue_bars); // bars built from the trades, the same live and in a backtest

    const auto sized = plan_of({{"qty", "0.5"}});
    ASSERT_TRUE(sized) << sized.error().detail;
    EXPECT_EQ(sized->risk.limits.max_position_quantity, Quantity<>(5, 1));
    EXPECT_EQ(sized->risk.limits.max_order_quantity, Quantity<>(10, 1)); // enough to flip the position
    EXPECT_EQ(sized->risk.limits.max_open_orders, 2u);
    ASSERT_TRUE(sized->risk.submit_rate);
    EXPECT_EQ(sized->risk.submit_rate->count, 10u);
}

TEST(EmaCrossFactoryTest, WhatItCannotTradeIsSaid) {
    EXPECT_EQ(plan_of({{"instrument", "nowhere"}}).error().detail, "nowhere is no instrument id");
    EXPECT_EQ(plan_of({{"qty", "0"}}).error().detail, "0 is no quantity");
    EXPECT_EQ(plan_of({{"qty", "lots"}}).error().detail, "lots is no quantity");
    EXPECT_EQ(plan_of({{"fast", "nine"}}).error().detail, "\"fast\": nine is no period of bars");
    EXPECT_EQ(plan_of({{"fast", "0"}}).error().detail, "\"fast\": 0 is no period of bars");
    EXPECT_EQ(plan_of({{"fast", "5"}, {"slow", "5"}}).error().detail, "the slow period, 5, must be longer than the fast one, 5");
    EXPECT_EQ(plan_of({{"fast", "21"}}).error().detail, "the slow period, 21, must be longer than the fast one, 21");

    EXPECT_EQ(plan_of({{"instrument", "nowhere"}}).error().errc, OptionErrc::invalid_value);
    EXPECT_EQ(plan_of({{"fast", "5"}, {"slow", "5"}}).error().errc, OptionErrc::conflict);
    // A program with no instrument of its own must be given one.
    EXPECT_EQ(scoof::robot::plan_of({}, "", builtin_strategies()).error().detail, "\"instrument\": which instrument to trade");
}

TEST(EmaCrossFactoryTest, ABacktestOfItTradesTheCrossoversWithinItsLimits) {
    const auto plan = plan_of({{"qty", "0.5"}, {"fast", "2"}, {"slow", "3"}});
    ASSERT_TRUE(plan) << plan.error().detail;
    auto instruments = scoof::robot::backtest_instruments(plan->instruments[0], {});
    ASSERT_TRUE(instruments) << instruments.error().detail;

    // Rising, so that the fast average is above the slow once both are warm; then falling, so
    // that it crosses below.
    RecordingReporter said;
    const auto result = scoof::robot::run_plan(*plan, std::move(*instruments), {.deposits = {{.currency = *scoof::Currency::from(8, "USDT"), .amount = Money<>(1000, 0)}}},
                                               a_trade_a_minute({10000, 10100, 10200, 10300, 10200, 9900, 9600, 9300, 9000}), said);
    ASSERT_TRUE(result) << result.error().detail;

    // Long 0.5, flipped to short with an order of 1.0, the most its limits allow, and closed
    // on stopping: all within the limits, so nothing denied.
    ASSERT_EQ(result->fills.size(), 3u);
    EXPECT_EQ(result->fills[0].side, scoof::OrderSide::Buy);
    EXPECT_EQ(result->fills[0].last_quantity, Quantity<>(500, 3));
    EXPECT_EQ(result->fills[1].side, scoof::OrderSide::Sell);
    EXPECT_EQ(result->fills[1].last_quantity, Quantity<>(1000, 3));
    EXPECT_EQ(result->fills[2].side, scoof::OrderSide::Buy);
    ASSERT_TRUE(result->risk);
    EXPECT_EQ(result->risk->checked, 3u);
    EXPECT_EQ(result->risk->denied, 0u);
    ASSERT_EQ(result->positions.size(), 1u);
    EXPECT_EQ(result->positions[0].side(), scoof::PositionSide::Flat);

    // A detail a bar once warm, its trades as information, nothing wrong.
    EXPECT_FALSE(said.lines(ReportLevel::detail).empty());
    EXPECT_TRUE(said.said(ReportLevel::info, "buy 0.500 to go long"));
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}

TEST(EmaCrossFactoryTest, WithTheVenuesBarsItCannotBeBacktested) {
    const auto plan = plan_of({{"venue-bars", "true"}});
    ASSERT_TRUE(plan) << plan.error().detail;
    auto instruments = scoof::robot::backtest_instruments(plan->instruments[0], {});
    ASSERT_TRUE(instruments);
    RecordingReporter said;
    const auto refused = scoof::robot::run_plan(*plan, std::move(*instruments), {}, a_trade_a_minute({10000, 10100}), said);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, scoof::VenueErrc::unsupported);
}
