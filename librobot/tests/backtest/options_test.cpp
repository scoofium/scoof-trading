#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "robot/backtest/BacktestOptions.h"
#include "robot/setup/OptionErrc.h"
#include "robot/strategy/StrategyRegistry.h"
#include "support/test_strategies.h"

namespace {
    using scoof::robot::OptionErrc;
    using scoof::robot::StrategyRegistry;

    template<std::size_t N>
    auto parse(const std::array<std::string_view, N>& args) {
        static const StrategyRegistry registry = scoof::robot::test::two_strategies();
        return scoof::robot::parse_backtest_options(args, registry);
    }
}

TEST(BacktestOptionsTest, TheStrategysOptionsAreTakenAsTheLiveRobotTakesThem) {
    const auto options = parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--strategy", "buyandhold", "--lots", "10", "--venue-bars"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->trades, std::vector<std::string>{"a.parquet"});
    EXPECT_EQ(options->strategy.strategy, "buyandhold");
    EXPECT_EQ(*options->strategy.params.find("lots"), "10");
    EXPECT_EQ(*options->strategy.params.find("venue-bars"), "true"); // refused when run, not when read
    EXPECT_EQ(options->taker_fee_ppm, 550);
    EXPECT_FALSE(options->verbose);
    EXPECT_TRUE(options->instruments.empty()); // the instrument is made of the options
}

TEST(BacktestOptionsTest, SavedInstrumentsAreGivenInPlaceOfMakingOne) {
    const auto options = parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--instruments", "one.json", "--instruments", "two.json"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->instruments, (std::vector<std::string>{"one.json", "two.json"}));

    const auto both = parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--instruments", "one.json", "--price-precision", "1"}));
    ASSERT_FALSE(both);
    EXPECT_EQ(both.error().errc, OptionErrc::conflict);
    EXPECT_EQ(both.error().detail, "--price-precision makes an instrument, but --instruments gives the venue's own: one or the other");
}

TEST(BacktestOptionsTest, OrderBooksAreGivenWithOrWithoutTrades) {
    const auto both = parse(std::to_array<std::string_view>({"--trades", "t.parquet", "--books", "one.parquet", "--books", "two.parquet"}));
    ASSERT_TRUE(both) << both.error().detail;
    EXPECT_EQ(both->books, (std::vector<std::string>{"one.parquet", "two.parquet"}));

    // Books alone will do: quotes are made of them.
    const auto alone = parse(std::to_array<std::string_view>({"--books", "one.parquet"}));
    ASSERT_TRUE(alone) << alone.error().detail;
    EXPECT_TRUE(alone->trades.empty());
}

TEST(BacktestOptionsTest, EveryOptionIsTaken) {
    const auto options = parse(std::to_array<std::string_view>(
        {"--trades", "a.parquet", "--trades", "b.parquet", "--base", "BTC", "--quote", "USDC", "--price-precision", "1", "--size-precision", "4", "--deposit", "2500.5",
         "--maker-fee-ppm", "-50", "--taker-fee-ppm", "300", "--latency-ms", "20", "--slippage-ticks", "2", "--verbose"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->trades, (std::vector<std::string>{"a.parquet", "b.parquet"}));
    EXPECT_EQ(options->base, "BTC");
    EXPECT_EQ(options->quote, "USDC");
    EXPECT_EQ(options->price_precision, 1u);
    EXPECT_EQ(options->size_precision, 4u);
    EXPECT_EQ(options->deposit, "2500.5");
    EXPECT_EQ(options->maker_fee_ppm, -50); // a rebate
    EXPECT_EQ(options->taker_fee_ppm, 300);
    EXPECT_EQ(options->latency, std::chrono::milliseconds(20));
    EXPECT_EQ(options->slippage_ticks, 2u);
    EXPECT_TRUE(options->verbose);
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--help"}))->help);
}

TEST(BacktestOptionsTest, WhatIsAskedWrongIsSaid) {
    EXPECT_EQ(scoof::robot::parse_backtest_options({}, StrategyRegistry()).error().detail, "no file of trades or order books: give one with --trades or --books");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue", "bybit"})).error().detail, "--venue: no such option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades"})).error().detail, "--trades needs a value, or is no option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--price-precision", "-1"})).error().detail, "--price-precision -1: a number, not below zero");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--taker-fee-ppm", "low"})).error().detail, "--taker-fee-ppm low: millionths of the notional");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--latency-ms", "-1"})).error().detail, "--latency-ms -1: a number of milliseconds");

    EXPECT_EQ(scoof::robot::parse_backtest_options({}, StrategyRegistry()).error().errc, OptionErrc::missing_option);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue", "bybit"})).error().errc, OptionErrc::unknown_option);
}
