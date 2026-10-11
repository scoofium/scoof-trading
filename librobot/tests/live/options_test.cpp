#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <string_view>

#include "robot/live/RobotOptions.h"
#include "robot/setup/OptionErrc.h"

namespace {
    using scoof::robot::Environment;
    using scoof::robot::OptionErrc;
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
    EXPECT_FALSE(options->quiet);
    EXPECT_FALSE(options->strategy.strategy);              // the first the program offers
    EXPECT_TRUE(options->strategy.params.given().empty()); // at their fallbacks
}

TEST(RobotOptionsTest, EveryOptionIsTaken) {
    const auto options = parse(std::to_array<std::string_view>({"--venue", "okx", "--env", "mainnet", "--confirm-mainnet", "--cancel-foreign-orders", "--seconds", "60",
                                                                "--quiet"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->venue, "okx");
    EXPECT_EQ(options->environment, Environment::mainnet);
    EXPECT_TRUE(options->confirm_mainnet);
    EXPECT_TRUE(options->cancel_foreign_orders);
    EXPECT_TRUE(options->quiet);
    EXPECT_EQ(options->duration, std::chrono::seconds(60));
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--help"}))->help);
}

TEST(RobotOptionsTest, WhatIsAskedWrongIsSaid) {
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--colour", "red"})).error().detail, "--colour: no such option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue"})).error().detail, "--venue needs a value, or is no option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--env", "paper"})).error().detail, "--env paper: demo, testnet or mainnet");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--seconds", "-5"})).error().detail, "--seconds -5: a number of seconds");

    EXPECT_EQ(parse(std::to_array<std::string_view>({"--colour", "red"})).error().errc, OptionErrc::unknown_option);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue"})).error().errc, OptionErrc::missing_value);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--env", "paper"})).error().errc, OptionErrc::invalid_value);
}

TEST(RobotOptionsTest, AStrategysParametersAreNoOptionsOfTheCommandLine) {
    // They are a strategy file's, which --config names; see strategy_file_test.cpp.
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--strategy", "emacross"})).error().errc, OptionErrc::unknown_option);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--qty", "0.5"})).error().errc, OptionErrc::unknown_option);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--config"})).error().errc, OptionErrc::missing_value);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--config", "/no/such/strategy.json"})).error().errc, OptionErrc::unreadable_file);
}
