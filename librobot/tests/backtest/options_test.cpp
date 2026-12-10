#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "robot/backtest/BacktestOptions.h"
#include "robot/setup/OptionErrc.h"

namespace {
    using scoof::robot::OptionErrc;
    using scoof::robot::parse_backtest_options;

    template<std::size_t N>
    auto parse(const std::array<std::string_view, N>& args) {
        return parse_backtest_options(args);
    }
}

TEST(BacktestOptionsTest, AFileOfTradesIsEnough) {
    const auto options = parse(std::to_array<std::string_view>({"--trades", "a.parquet"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->trades, std::vector<std::string>{"a.parquet"});
    EXPECT_FALSE(options->strategy.strategy);              // the first the program offers
    EXPECT_TRUE(options->strategy.params.given().empty()); // at their fallbacks
    EXPECT_EQ(options->taker_fee_ppm, 550);
    EXPECT_FALSE(options->verbose);
    EXPECT_TRUE(options->instruments.empty()); // the instrument is made of the options
}

TEST(BacktestOptionsTest, AStrategysParametersAreNoOptionsOfTheCommandLine) {
    // They are a strategy file's, which --config names, the same the live robot takes.
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--strategy", "emacross"})).error().errc, OptionErrc::unknown_option);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--fast", "5"})).error().errc, OptionErrc::unknown_option);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--config", "/no/such/strategy.json"})).error().errc, OptionErrc::unreadable_file);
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

    // Funding rates come with either.
    const auto funding = parse(std::to_array<std::string_view>({"--books", "one.parquet", "--funding", "rates.parquet"}));
    ASSERT_TRUE(funding) << funding.error().detail;
    EXPECT_EQ(funding->funding, (std::vector<std::string>{"rates.parquet"}));
    const auto liquidations = parse(std::to_array<std::string_view>({"--trades", "t.parquet", "--liquidations", "l.parquet"}));
    ASSERT_TRUE(liquidations) << liquidations.error().detail;
    EXPECT_EQ(liquidations->liquidations, (std::vector<std::string>{"l.parquet"}));

    // Books alone will do: quotes are made of them.
    const auto alone = parse(std::to_array<std::string_view>({"--books", "one.parquet"}));
    ASSERT_TRUE(alone) << alone.error().detail;
    EXPECT_TRUE(alone->trades.empty());
}

TEST(BacktestOptionsTest, ARecordingIsGivenByItsDirectory) {
    const auto options = parse(std::to_array<std::string_view>({"--data", "recordings/BTCUSDT-LINEAR.BYBIT", "--from", "2026-10-01", "--to", "2026-10-07"}));
    ASSERT_TRUE(options) << options.error().detail;
    EXPECT_EQ(options->data, "recordings/BTCUSDT-LINEAR.BYBIT");
    using namespace std::chrono;
    EXPECT_EQ(options->from, sys_days(2026y / October / 1));
    EXPECT_EQ(options->to, sys_days(2026y / October / 7));
    EXPECT_TRUE(options->trades.empty()); // found in it, when run

    // Alone, it is enough; its days are all of it.
    const auto alone = parse(std::to_array<std::string_view>({"--data", "rec/X.BYBIT"}));
    ASSERT_TRUE(alone) << alone.error().detail;
    EXPECT_FALSE(alone->from);
    EXPECT_FALSE(alone->to);

    // The options that make an instrument are kept to be refused if the recording has its own.
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--data", "d", "--size-precision", "2", "--base", "BTC"}))->makes_instrument, "--size-precision");
}

TEST(BacktestOptionsTest, ARecordingIsNotGivenWithFilesOrDaysWithoutOne) {
    const auto files = parse(std::to_array<std::string_view>({"--data", "d", "--trades", "a.parquet"}));
    ASSERT_FALSE(files);
    EXPECT_EQ(files.error().errc, OptionErrc::conflict);
    EXPECT_EQ(files.error().detail, "--data finds the recording's files itself: no --trades, --quotes, --books, --funding or --liquidations with it");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--data", "d", "--funding", "f.parquet"})).error().errc, OptionErrc::conflict);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--data", "d", "--liquidations", "l.parquet"})).error().errc, OptionErrc::conflict);

    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--to", "2026-10-01"})).error().detail,
              "--to chooses the days of a recording: give one with --data");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--data", "d", "--from", "2026-10-02", "--to", "2026-10-01"})).error().detail,
              "--to 2026-10-01 is before --from 2026-10-02");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--data", "d", "--from", "1 October"})).error().detail, "--from 1 October: a day, as 2026-10-01");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--data", "d", "--from", "2026-10-01T10"})).error().errc, OptionErrc::invalid_value);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--data", "d", "--from", "2026-02-30"})).error().errc, OptionErrc::invalid_value);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--data", "d", "--to", "2026-02-29"})).error().errc, OptionErrc::invalid_value);
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--data", "d", "--to", "2024-02-29"}))) << "a leap year's";
}

TEST(BacktestOptionsTest, QuotesAreGivenWithoutBooks) {
    const auto quotes = parse(std::to_array<std::string_view>({"--quotes", "q.parquet", "--trades", "t.parquet"}));
    ASSERT_TRUE(quotes) << quotes.error().detail;
    EXPECT_EQ(quotes->quotes, std::vector<std::string>{"q.parquet"});
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--quotes", "q.parquet"}))); // alone too

    // Books make quotes of their own.
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--quotes", "q.parquet", "--books", "b.parquet"})).error().detail,
              "--books make the quotes of their best bid and ask: no --quotes with them");
}

TEST(BacktestOptionsTest, EveryOptionIsTaken) {
    const auto options = parse(std::to_array<std::string_view>(
        {"--trades", "a.parquet", "--trades", "b.parquet", "--base", "BTC", "--quote", "USDC", "--price-precision", "1", "--size-precision", "4", "--deposit", "2500.5",
         "--maker-fee-ppm", "-50", "--taker-fee-ppm", "300", "--latency-ms", "20", "--slippage-ticks", "2", "--verbose", "--out", "results/run1", "--touch-fills", "always"}));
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
    EXPECT_EQ(options->out, "results/run1");
    EXPECT_EQ(options->touch, scoof::sim::TouchFill::Always);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades", "a.parquet"}))->touch, scoof::sim::TouchFill::Queue); // by its place in the queue
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--touch-fills", "never"}))->touch, scoof::sim::TouchFill::Never);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--touch-fills", "sometimes"})).error().detail, "--touch-fills sometimes: never, queue or always");
    EXPECT_TRUE(parse(std::to_array<std::string_view>({"--help"}))->help);
}

TEST(BacktestOptionsTest, WhatIsAskedWrongIsSaid) {
    EXPECT_EQ(parse_backtest_options({}).error().detail, "nothing to replay: give a recording with --data, or files with --trades, --quotes or --books");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue", "bybit"})).error().detail, "--venue: no such option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades"})).error().detail, "--trades needs a value, or is no option");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--price-precision", "-1"})).error().detail, "--price-precision -1: a number, not below zero");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--taker-fee-ppm", "low"})).error().detail, "--taker-fee-ppm low: millionths of the notional");
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--latency-ms", "-1"})).error().detail, "--latency-ms -1: a number of milliseconds");

    EXPECT_EQ(parse_backtest_options({}).error().errc, OptionErrc::missing_option);
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--venue", "bybit"})).error().errc, OptionErrc::unknown_option);
}

TEST(OptionErrcTest, NamesEachError) {
    EXPECT_EQ(to_string(OptionErrc::unknown_option), "unknown option");
    EXPECT_EQ(to_string(OptionErrc::invalid_file), "invalid file");
    for (std::uint8_t i = 0; i <= static_cast<std::uint8_t>(OptionErrc::invalid_file); ++i) {
        EXPECT_NE(to_string(static_cast<OptionErrc>(i)), "?") << int{i};
    }
}

TEST(BacktestOptionsTest, AnOptionIsNoValueOfTheOneBefore) {
    // Else --help would be a strategy file, or a directory to write results into, of that name.
    for (const std::string_view option: {"--config", "--out", "--trades", "--data"}) {
        const auto refused = parse(std::to_array<std::string_view>({option, "--help"}));
        ASSERT_FALSE(refused) << option;
        EXPECT_EQ(refused.error().errc, OptionErrc::missing_value) << option;
    }
    // A value of one "-" is taken, as a rebate is.
    EXPECT_EQ(parse(std::to_array<std::string_view>({"--trades", "a.parquet", "--maker-fee-ppm", "-50"}))->maker_fee_ppm, -50);
}
