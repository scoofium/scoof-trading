#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <string_view>

#include "robot/live/RobotOptions.h"
#include "robot/setup/OptionErrc.h"
#include "robot/strategy/StrategyRegistry.h"
#include "support/test_strategies.h"

namespace {
    using scoof::robot::Environment;
    using scoof::robot::OptionErrc;
    using scoof::robot::StrategyRegistry;

    template<std::size_t N>
    auto parse(const std::array<std::string_view, N>& args) {
        static const StrategyRegistry registry = scoof::robot::test::two_strategies();
        return scoof::robot::parse_options(args, registry);
    }
}

TEST(RobotOptionsTest, NothingGivenIsBybitsDemo) {
    const auto options = scoof::robot::parse_options({}, StrategyRegistry());
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->venue, "bybit");
    EXPECT_EQ(options->environment, Environment::demo);
    EXPECT_FALSE(options->confirm_mainnet);
    EXPECT_FALSE(options->cancel_foreign_orders);
    EXPECT_FALSE(options->quiet);
    EXPECT_FALSE(options->strategy.strategy);              // the first the registry has
    EXPECT_TRUE(options->strategy.params.given().empty()); // at their fallbacks
}

TEST(RobotOptionsTest, EveryOptionIsTaken) {
    const auto options = parse(std::to_array<std::string_view>({"--venue", "okx", "--env", "mainnet", "--confirm-mainnet", "--cancel-foreign-orders", "--strategy",
                                                                "buyandhold", "--instrument", "ETH-USDT-SWAP.OKX", "--lots", "10", "--venue-bars", "--seconds", "60",
                                                                "--quiet"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->venue, "okx");
    EXPECT_EQ(options->environment, Environment::mainnet);
    EXPECT_TRUE(options->confirm_mainnet);
    EXPECT_TRUE(options->cancel_foreign_orders);
    EXPECT_TRUE(options->quiet);
    EXPECT_EQ(options->duration, std::chrono::seconds(60));
    // The strategy's, kept as given: what they are worth is the strategy's to say.
    EXPECT_EQ(options->strategy.strategy, "buyandhold");
    EXPECT_EQ(*options->strategy.params.find("instrument"), "ETH-USDT-SWAP.OKX");
    EXPECT_EQ(*options->strategy.params.find("lots"), "10");
    EXPECT_EQ(*options->strategy.params.find("venue-bars"), "true");
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--help"}))->help);
}

TEST(RobotOptionsTest, WhatIsAskedWrongIsSaid) {
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--colour", "red"})).error().detail, "--colour: no such option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue"})).error().detail, "--venue needs a value, or is no option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--lots"})).error().detail, "--lots needs a value");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--env", "paper"})).error().detail, "--env paper: demo, testnet or mainnet");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--seconds", "-5"})).error().detail, "--seconds -5: a number of seconds");

    EXPECT_EQ(parse(std::to_array<std::string_view>({"--colour", "red"})).error().errc, OptionErrc::unknown_option);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue"})).error().errc, OptionErrc::missing_value);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--env", "paper"})).error().errc, OptionErrc::invalid_value);

    // An option of no strategy offered is no option at all.
    EXPECT_EQ(scoof::robot::parse_options(std::to_array<std::string_view>({"--lots", "5"}), StrategyRegistry()).error().errc, OptionErrc::unknown_option);
}
