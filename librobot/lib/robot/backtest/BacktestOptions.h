#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "robot/setup/OptionError.h"
#include "robot/setup/StrategyOptions.h"
#include "sim/matching/TouchFill.h"

namespace scoof::robot {
    // What the robot is asked to backtest, from its command line: what to trade, as the live
    // robot is asked too, the files of past trades to trade it over, and the venue simulated.
    struct BacktestOptions final {
        StrategyOptions strategy{};
        std::vector<std::string> trades{}; // Parquet files of the one instrument's trades, each in time order
        // Parquet files of its order book's updates, each in time order: the book is replayed
        // to the strategy, and its best bid and ask are the quotes orders are filled against.
        std::vector<std::string> books{};
        // Parquet files of its funding rates, each in time order, which the simulated venue
        // charges its position at.
        std::vector<std::string> funding{};
        // The venue's instruments request, as answered and saved: the instrument is then the
        // venue's own, as the live robot loads it. One file a page.
        std::vector<std::string> instruments{};
        // Without those, the instrument is made here: a linear perpetual, settled in its quote
        // currency, at these precisions.
        std::optional<std::string> base{}; // what the symbol has before the quote currency if not given
        std::string quote = "USDT";
        std::uint32_t price_precision = 2;
        std::uint32_t size_precision = 3;
        // The simulated venue's account and terms.
        std::string deposit = "10000"; // of the currency the instrument settles in
        std::int64_t maker_fee_ppm = 200;
        std::int64_t taker_fee_ppm = 550;
        std::chrono::milliseconds latency{0};
        std::uint32_t slippage_ticks = 0;
        // When a resting limit order fills on a trade at its price: by its place in the queue,
        // unless asked otherwise; see sim::TouchFill.
        sim::TouchFill touch = sim::TouchFill::Queue;
        // A directory to write the round trips and the equity curve into, as CSV; none if not given.
        std::optional<std::string> out{};
        bool verbose = false; // with the details: each bar the strategy takes, each round trip
        bool help = false;
    };

    // The options, for a program's usage after its own name; the strategies' are the
    // registry's to list, see StrategyRegistry::usage().
    inline constexpr std::string_view BACKTEST_USAGE =
        "  [--trades FILE ...] [--books FILE ...] [--funding FILE ...] [--config FILE] [--verbose]\n"
        "  [--instruments FILE ...] [--base CCY] [--quote CCY] [--price-precision N] [--size-precision N]\n"
        "  [--deposit AMOUNT] [--maker-fee-ppm N] [--taker-fee-ppm N] [--latency-ms N] [--slippage-ticks N]\n"
        "  [--touch-fills never|queue|always] [--out DIR]\n"
        "  --config: the strategy and its parameters, a JSON file, the same the live robot takes; without it, the\n"
        "         first strategy at its fallbacks. There are no venue's bars, only those built from the trades\n"
        "  --trades: Parquet files of one instrument's trades, every row taken as the strategy's instrument's\n"
        "  --books: Parquet files of its order book's updates; the book is replayed, and its best bid and ask\n"
        "         become the quotes orders are filled against, so that the spread is paid; without any, a\n"
        "         market order fills at the last trade's price\n"
        "  at least one file of either; they are merged by time\n"
        "  --funding: Parquet files of its funding rates, which the simulated venue charges its position at\n"
        "         each funding time; without any, a position pays no funding\n"
        "  --instruments: the venue's instruments request as saved, the instrument then being the venue's own;\n"
        "         one --instruments a page; without any, the instrument is a linear perpetual made of --base,\n"
        "         --quote and the precisions\n"
        "  --touch-fills: when a resting limit order fills on a trade at its own price: never, only when a trade\n"
        "         goes through it; queue, the default, once what stood ahead of it has traded, which wants\n"
        "         --books to know what stands at each price; always, on every such trade, as if it stood first\n"
        "  --out: a directory to write trades.csv, a round trip a row, and equity.csv, the account's worth over\n"
        "         time, into\n"
        "  --verbose says what happens all the time too, each bar a strategy takes, and lists each round trip\n"
        "  defaults: --quote USDT --price-precision 2 --size-precision 3 --deposit 10000 --maker-fee-ppm 200\n"
        "            --taker-fee-ppm 550 --latency-ms 0 --slippage-ticks 0; fees are millionths of a fill's notional";

    // The options `args` give, the program's name not among them, the strategy and its
    // parameters as the file --config names has them. Why not, for an argument it does not
    // know, a value missing or not a number, a strategy file that cannot be read, no file of
    // trades or books, or saved instruments together with options that make one.
    [[nodiscard]]
    std::expected<BacktestOptions, OptionError> parse_backtest_options(std::span<const std::string_view> args);
}
