#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <string>
#include <string_view>
#include <vector>

#include "scoof/backtest_robot/BacktestOptions.h"

namespace {
    using scoof::robot::parse_backtest_options;

    template<std::size_t N>
    auto parse(const std::array<std::string_view, N>& args) {
        return parse_backtest_options(args);
    }
}

TEST(BacktestOptionsTest, TheStrategysOptionsAreTheLiveRobots) {
    const auto options = parse(std::to_array<std::string_view>({"--trades", "a.parquet"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->trades, std::vector<std::string>{"a.parquet"});
    EXPECT_FALSE(options->strategy.instrument);
    EXPECT_EQ(options->strategy.qty, "0.001");
    EXPECT_FALSE(options->strategy.strategy);           // the first the registry has
    EXPECT_TRUE(options->strategy.params.given().empty()); // at its fallbacks
    EXPECT_EQ(options->strategy.bars, "1-MINUTE");
    EXPECT_FALSE(options->strategy.venue_bars);
    EXPECT_EQ(options->taker_fee_ppm, 550);
    EXPECT_TRUE(options->instruments.empty()); // the instrument is made of the options
}

TEST(BacktestOptionsTest, SavedInstrumentsAreGivenInPlaceOfMakingOne) {
    const auto options = parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--instruments", "one.json", "--instruments", "two.json"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->instruments, (std::vector<std::string>{"one.json", "two.json"}));

    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--instruments", "one.json", "--price-precision", "1"})).error().detail,
              "--price-precision makes an instrument, but --instruments gives the venue's own: one or the other");
}

TEST(BacktestOptionsTest, EveryOptionIsTaken) {
    const auto options = parse(std::to_array<std::string_view>(
        {"--trades", "a.parquet", "--trades", "b.parquet", "--instrument", "BTC-USDT-SWAP.OKX", "--qty", "0.01", "--fast", "5", "--slow", "30", "--bars", "5-MINUTE",
         "--base", "BTC", "--quote", "USDC", "--price-precision", "1", "--size-precision", "4", "--deposit", "2500.5", "--maker-fee-ppm", "-50", "--taker-fee-ppm",
         "300", "--latency-ms", "20", "--slippage-ticks", "2"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->trades, (std::vector<std::string>{"a.parquet", "b.parquet"}));
    EXPECT_EQ(options->strategy.instrument, "BTC-USDT-SWAP.OKX");
    EXPECT_EQ(options->strategy.qty, "0.01");
    ASSERT_NE(options->strategy.params.find("fast"), nullptr);
    EXPECT_EQ(*options->strategy.params.find("fast"), "5");
    EXPECT_EQ(*options->strategy.params.find("slow"), "30");
    EXPECT_EQ(options->strategy.bars, "5-MINUTE");
    EXPECT_EQ(options->base, "BTC");
    EXPECT_EQ(options->quote, "USDC");
    EXPECT_EQ(options->price_precision, 1u);
    EXPECT_EQ(options->size_precision, 4u);
    EXPECT_EQ(options->deposit, "2500.5");
    EXPECT_EQ(options->maker_fee_ppm, -50); // a rebate
    EXPECT_EQ(options->taker_fee_ppm, 300);
    EXPECT_EQ(options->latency, std::chrono::milliseconds(20));
    EXPECT_EQ(options->slippage_ticks, 2u);
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--help"}))->help);
    EXPECT_FALSE(options->verbose);
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--verbose"}))->verbose);
}

TEST(BacktestOptionsTest, WhatIsAskedWrongIsSaid) {
    EXPECT_EQ(parse_backtest_options({}).error().detail, "no file of trades: give one with --trades");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue", "bybit"})).error().detail, "--venue: no such option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades"})).error().detail, "--trades needs a value, or is no option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--price-precision", "-1"})).error().detail, "--price-precision -1: a number, not below zero");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--taker-fee-ppm", "low"})).error().detail, "--taker-fee-ppm low: millionths of the notional");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--latency-ms", "-1"})).error().detail, "--latency-ms -1: a number of milliseconds");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades", "a", "--venue-bars"})).error().detail,
              "--venue-bars: a backtest has no venue's bars, only those built from the trades");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades", "a", "--fast", "21"})).error().detail, "the slow period, 21, must be longer than the fast one, 21");

    EXPECT_EQ(parse_backtest_options({}).error().errc, scoof::robot::OptionErrc::missing_option);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue", "bybit"})).error().errc, scoof::robot::OptionErrc::unknown_option);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades", "a", "--venue-bars"})).error().errc, scoof::robot::OptionErrc::conflict);
}
