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
    EXPECT_EQ(options->reserves, (std::vector<scoof::live::Reserve>{{.currency = "BTC", .amount = scoof::Money(5, 1)}, {.currency = "USDT", .amount = scoof::Money(1000, 0)}}));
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

TEST(RobotOptionsTest, TsdbIsAHostAndPerhapsAPort) {
    EXPECT_TRUE(parse_options({})->tsdb_host.empty());
    const auto host = parse(std::to_array<std::string_view>({"--tsdb", "tsdb.local"}));
    ASSERT_TRUE(host) << host.error().detail;
    EXPECT_EQ(host->tsdb_host, "tsdb.local");
    EXPECT_EQ(host->tsdb_port, "9000");

    const auto both = parse(std::to_array<std::string_view>({"--tsdb", "[::1]:9100", "--tsdb-prefix", "demo_"}));
    ASSERT_TRUE(both) << both.error().detail;
    EXPECT_EQ(both->tsdb_host, "::1");
    EXPECT_EQ(both->tsdb_port, "9100");
    EXPECT_EQ(both->tsdb_prefix, "demo_");

    EXPECT_EQ(parse(std::to_array<std::string_view>({"--tsdb", ""})).error().errc, OptionErrc::invalid_value);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--tsdb", "tsdb.local", "--tsdb-prefix", ""})).error().errc, OptionErrc::invalid_value);
    // A prefix of tables, with nowhere to make them.
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--tsdb-prefix", "demo_"})).error().errc, OptionErrc::conflict);
}

TEST(RobotOptionsTest, TheMarketIsWrittenUnlessToldNot) {
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--tsdb", "tsdb.local"}))->tsdb_market);
    const auto orders_only = parse(std::to_array<std::string_view>({"--tsdb", "tsdb.local", "--tsdb-no-market"}));
    ASSERT_TRUE(orders_only) << orders_only.error().detail;
    EXPECT_FALSE(orders_only->tsdb_market);
    // Nowhere to write: a conflict, as --tsdb-prefix alone is.
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--tsdb-no-market"})).error().errc, OptionErrc::conflict);
}

TEST(RobotOptionsTest, HelpIsGivenWhateverOptionsDoNotGoTogether) {
    // --tsdb-prefix without --tsdb, which only matters to a run, which help is not.
    const auto options = parse(std::to_array<std::string_view>({"--tsdb-prefix", "demo_", "--help"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_TRUE(options->help);
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--tsdb-no-market", "--help"}))->help);
}

TEST(RobotOptionsTest, AnOptionIsNoValueOfTheOneBefore) {
    // Else --help would be a strategy file, or a log file, of that name.
    for (const std::string_view option: {"--config", "--log", "--venue", "--tsdb-prefix"}) {
        const auto refused = parse(std::to_array<std::string_view>({option, "--help"}));
        ASSERT_FALSE(refused) << option;
        EXPECT_EQ(refused.error().errc, OptionErrc::missing_value) << option;
    }
    // A value of one "-" is taken, for its option to refuse as it would any other.
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--seconds", "-5"})).error().errc, OptionErrc::invalid_value);
}
