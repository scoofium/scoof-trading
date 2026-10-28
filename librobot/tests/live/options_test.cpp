#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <string_view>
#include <vector>

#include "live/venue/Reserve.h"
#include "model/domain/Money.h"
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

TEST(RobotOptionsTest, RedisIsOffUnlessAHostIsGiven) {
    const auto none = parse_options({});
    ASSERT_TRUE(none);
    EXPECT_TRUE(none->redis_host.empty());

    const auto host = parse(std::to_array<std::string_view>({"--redis", "dash.local"}));
    ASSERT_TRUE(host) << host.error().detail;
    EXPECT_EQ(host->redis_host, "dash.local");
    EXPECT_EQ(host->redis_port, "6379");
    EXPECT_EQ(host->redis_prefix, "scoof");

    const auto both = parse(std::to_array<std::string_view>({"--redis", "127.0.0.1:6380", "--redis-prefix", "ema-btc"}));
    ASSERT_TRUE(both) << both.error().detail;
    EXPECT_EQ(both->redis_host, "127.0.0.1");
    EXPECT_EQ(both->redis_port, "6380");
    EXPECT_EQ(both->redis_prefix, "ema-btc");

    const auto ipv6 = parse(std::to_array<std::string_view>({"--redis", "[::1]:7000"}));
    ASSERT_TRUE(ipv6) << ipv6.error().detail;
    EXPECT_EQ(ipv6->redis_host, "::1");
    EXPECT_EQ(ipv6->redis_port, "7000");
}

TEST(RobotOptionsTest, ARedisAddressThatIsNoneIsSaid) {
    for (const std::string_view address: {"", ":6379", "host:", "host:0", "host:65536", "host:port", "[::1", "[::1]6379", "[::1]:"}) {
        const auto options = parse(std::to_array<std::string_view>({"--redis", address}));
        ASSERT_FALSE(options) << address;
        EXPECT_EQ(options.error().errc, OptionErrc::invalid_value) << address;
    }
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--redis", "host:port"})).error().detail, "--redis host:port: a host, and perhaps :port");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--redis-prefix", ""})).error().errc, OptionErrc::invalid_value);
}

TEST(RobotOptionsTest, ARedisPrefixWantsARedis) {
    const auto alone = parse(std::to_array<std::string_view>({"--redis-prefix", "ema-btc"}));
    ASSERT_FALSE(alone);
    EXPECT_EQ(alone.error().errc, OptionErrc::conflict);
    // In either order with --redis.
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--redis-prefix", "ema-btc", "--redis", "localhost"})));
}

TEST(RobotOptionsTest, ARunLongerThanATimerCanCountIsRefused) {
    // Timers count nanoseconds: some 292 years.
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--seconds", "9000000000"})));
    const auto too_long = parse(std::to_array<std::string_view>({"--seconds", "10000000000"}));
    ASSERT_FALSE(too_long);
    EXPECT_EQ(too_long.error().errc, OptionErrc::invalid_value);
}

TEST(RobotOptionsTest, ReservesAreCoinsAndAmountsAsWritten) {
    const auto options = parse(std::to_array<std::string_view>({"--reserve", "BTC=0.5", "--reserve", "USDT=1000"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->reserves, (std::vector<scoof::live::Reserve>{{.currency = "BTC", .amount = scoof::Money<>(5, 1)}, {.currency = "USDT", .amount = scoof::Money<>(1000, 0)}}));
    EXPECT_TRUE(parse_options({})->reserves.empty());

    for (const std::string_view wrong: {"BTC", "=0.5", "BTC=", "BTC=-1", "BTC=1e3"}) {
        const auto refused = parse(std::to_array<std::string_view>({"--reserve", wrong}));
        ASSERT_FALSE(refused) << wrong;
        EXPECT_EQ(refused.error().errc, OptionErrc::invalid_value) << wrong;
    }
    const auto twice = parse(std::to_array<std::string_view>({"--reserve", "BTC=0.5", "--reserve", "BTC=1"}));
    ASSERT_FALSE(twice);
    EXPECT_EQ(twice.error().errc, OptionErrc::conflict);
}

TEST(RobotOptionsTest, ALogIsAFile) {
    EXPECT_TRUE(parse_options({})->log.empty());
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--log", "robot.log"}))->log, "robot.log");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--log", ""})).error().errc, OptionErrc::invalid_value);
}
