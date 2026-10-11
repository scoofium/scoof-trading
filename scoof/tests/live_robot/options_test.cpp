#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <string_view>

#include "scoof/live_robot/RobotOptions.h"

namespace {
    using scoof::robot::Environment;
    using scoof::robot::parse_options;

    template<std::size_t N>
    auto parse(const std::array<std::string_view, N>& args) {
        return parse_options(args);
    }
}

TEST(RobotOptionsTest, NothingGivenIsBybitsDemo) {
    const auto options = parse_options({});
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->venue, "bybit");
    EXPECT_EQ(options->environment, Environment::demo);
    EXPECT_FALSE(options->confirm_mainnet);
    EXPECT_FALSE(options->cancel_foreign_orders);
    EXPECT_FALSE(options->strategy.instrument);
    EXPECT_FALSE(options->strategy.strategy);           // the first the registry has
    EXPECT_TRUE(options->strategy.params.given().empty()); // at its fallbacks
    EXPECT_FALSE(options->strategy.venue_bars); // bars built from the trades, as in a backtest
}

TEST(RobotOptionsTest, EveryOptionIsTaken) {
    const auto options = parse(std::to_array<std::string_view>({"--venue", "okx", "--env", "mainnet", "--confirm-mainnet", "--cancel-foreign-orders", "--instrument",
                                                                "ETH-USDT-SWAP.OKX", "--qty", "0.01", "--fast", "5", "--slow", "30", "--bars", "5-MINUTE",
                                                                "--seconds", "60"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->venue, "okx");
    EXPECT_EQ(options->environment, Environment::mainnet);
    EXPECT_TRUE(options->confirm_mainnet);
    EXPECT_TRUE(options->cancel_foreign_orders);
    EXPECT_EQ(options->strategy.instrument, "ETH-USDT-SWAP.OKX");
    EXPECT_EQ(options->strategy.qty, "0.01");
    ASSERT_NE(options->strategy.params.find("fast"), nullptr);
    EXPECT_EQ(*options->strategy.params.find("fast"), "5");
    EXPECT_EQ(*options->strategy.params.find("slow"), "30");
    EXPECT_EQ(options->strategy.bars, "5-MINUTE");
    EXPECT_EQ(options->duration, std::chrono::seconds(60));
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--help"}))->help);
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--venue-bars", "--seconds", "5"}))->strategy.venue_bars);
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--quiet"}))->quiet);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--strategy", "emacross"}))->strategy.strategy, "emacross");
}

TEST(RobotOptionsTest, WhatIsAskedWrongIsSaid) {
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--colour", "red"})).error().detail, "--colour: no such option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue"})).error().detail, "--venue needs a value, or is no option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--qty"})).error().detail, "--qty needs a value");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--env", "paper"})).error().detail, "--env paper: demo, testnet or mainnet");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--fast", "nine"})).error().detail, "--fast nine: a period of bars");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--fast", "0"})).error().detail, "--fast 0: a period of bars");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--seconds", "-5"})).error().detail, "--seconds -5: a number of seconds");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--fast", "21"})).error().detail, "the slow period, 21, must be longer than the fast one, 21");

    EXPECT_EQ(parse(std::to_array<std::string_view>({"--colour", "red"})).error().errc, scoof::robot::OptionErrc::unknown_option);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue"})).error().errc, scoof::robot::OptionErrc::missing_value);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--qty"})).error().errc, scoof::robot::OptionErrc::missing_value);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--fast", "nine"})).error().errc, scoof::robot::OptionErrc::invalid_value);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--fast", "21"})).error().errc, scoof::robot::OptionErrc::conflict);

    const auto unknown = parse(std::to_array<std::string_view>({"--strategy", "martingale"}));
    ASSERT_FALSE(unknown);
    EXPECT_EQ(unknown.error().errc, scoof::robot::OptionErrc::invalid_value);
    EXPECT_EQ(unknown.error().detail, "--strategy martingale: one of emacross");
}
