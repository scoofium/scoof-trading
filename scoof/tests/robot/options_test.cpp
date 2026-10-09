#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <string_view>

#include "robot/RobotOptions.h"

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
    ASSERT_TRUE(options) << options.error();
    EXPECT_EQ(options->venue, "bybit");
    EXPECT_EQ(options->environment, Environment::demo);
    EXPECT_FALSE(options->confirm_mainnet);
    EXPECT_FALSE(options->cancel_foreign_orders);
    EXPECT_FALSE(options->instrument);
    EXPECT_EQ(options->fast, 9u);
    EXPECT_EQ(options->slow, 21u);
}

TEST(RobotOptionsTest, EveryOptionIsTaken) {
    const auto options = parse(std::to_array<std::string_view>({"--venue", "okx", "--env", "mainnet", "--confirm-mainnet", "--cancel-foreign-orders", "--instrument",
                                                                "ETH-USDT-SWAP.OKX", "--qty", "0.01", "--fast", "5", "--slow", "30", "--bars", "5-MINUTE",
                                                                "--seconds", "60"}));
    ASSERT_TRUE(options) << options.error();
    EXPECT_EQ(options->venue, "okx");
    EXPECT_EQ(options->environment, Environment::mainnet);
    EXPECT_TRUE(options->confirm_mainnet);
    EXPECT_TRUE(options->cancel_foreign_orders);
    EXPECT_EQ(options->instrument, "ETH-USDT-SWAP.OKX");
    EXPECT_EQ(options->qty, "0.01");
    EXPECT_EQ(options->fast, 5u);
    EXPECT_EQ(options->slow, 30u);
    EXPECT_EQ(options->bars, "5-MINUTE");
    EXPECT_EQ(options->duration, std::chrono::seconds(60));
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--help"}))->help);
}

TEST(RobotOptionsTest, WhatIsAskedWrongIsSaid) {
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--colour", "red"})).error(), "--colour: no such option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue"})).error(), "--venue needs a value, or is no option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--env", "paper"})).error(), "--env paper: demo, testnet or mainnet");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--fast", "nine"})).error(), "--fast nine: a period of bars");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--fast", "0"})).error(), "--fast 0: a period of bars");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--seconds", "-5"})).error(), "--seconds -5: a number of seconds");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--fast", "21"})).error(), "the slow period, 21, must be longer than the fast one, 21");
}

TEST(RobotOptionsTest, EnvironmentsAreNamedBothWays) {
    for (const Environment environment: {Environment::mainnet, Environment::testnet, Environment::demo}) {
        EXPECT_EQ(scoof::robot::parse_environment(scoof::robot::to_string(environment)), environment);
    }
    EXPECT_FALSE(scoof::robot::parse_environment("Demo"));
}
