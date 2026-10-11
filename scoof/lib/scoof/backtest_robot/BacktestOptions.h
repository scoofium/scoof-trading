#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "scoof/robot/OptionError.h"
#include "scoof/robot/StrategyOptions.h"
#include "scoof/strategy/BuiltinStrategies.h"
#include "scoof/strategy/StrategyRegistry.h"

namespace scoof::robot {
    // What the robot is asked to backtest, from its command line: what to trade, as the live
    // robot is asked too, the files of past trades to trade it over, and the venue simulated.
    struct BacktestOptions final {
        // On bars built from the trades, as live: the files have no bars of a venue's own.
        StrategyOptions strategy{};
        std::vector<std::string> trades{}; // Parquet files of the instrument's trades, each in time order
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
        bool verbose = false; // with the details: each bar the strategy takes
        bool help = false;
    };

    // The instrument backtested unless another is given: that of the recordings in data/.
    inline constexpr std::string_view BACKTEST_INSTRUMENT = "SOLUSDT-PERP.BINANCE";

    inline constexpr std::string_view BACKTEST_USAGE =
        "usage: scoof_backtest --trades FILE [--trades FILE ...] [--instrument ID] [--qty QTY] [--bars SPEC]\n"
        "                      [--strategy NAME] [the strategy's options] [--verbose]\n"
        "                      [--instruments FILE ...] [--base CCY] [--quote CCY] [--price-precision N] [--size-precision N]\n"
        "                      [--deposit AMOUNT]\n"
        "                      [--maker-fee-ppm N] [--taker-fee-ppm N] [--latency-ms N] [--slippage-ticks N]\n"
        "  the strategy's options are scoof_robot's, and mean the same; the bars are built from the trades, as its are,\n"
        "  and there are no venue's bars to trade on instead\n"
        "  --instruments: the venue's instruments request as saved, the instrument then being the venue's own, e.g.\n"
        "         curl 'https://api.bybit.com/v5/market/instruments-info?category=linear&limit=1000' > linear.json\n"
        "         curl 'https://www.okx.com/api/v5/public/instruments?instType=SWAP' > swap.json\n"
        "         one --instruments a page; without any, the instrument is a linear perpetual made of --base, --quote and\n"
        "         the precisions\n"
        "  files: Parquet, as data/ records trades (trade_time, received_time, price, quantity, is_buyer_maker, trade_id),\n"
        "         every row taken as the instrument's\n"
        "  --verbose says what happens all the time too, each bar the strategy takes\n"
        "  defaults: --instrument SOLUSDT-PERP.BINANCE --qty 0.001 --bars 1-MINUTE --quote USDT\n"
        "            --price-precision 2 --size-precision 3 --deposit 10000 --maker-fee-ppm 200 --taker-fee-ppm 550\n"
        "            --latency-ms 0 --slippage-ticks 0; fees are millionths of a fill's notional";

    // The options `args` give, the program's name not among them; why not, for an argument it
    // does not know, a value missing or not a number, no file of trades, the venue's bars asked
    // for, saved instruments together with options that make one, or what the strategy's
    // options refuse.
    [[nodiscard]]
    std::expected<BacktestOptions, OptionError> parse_backtest_options(std::span<const std::string_view> args,
                                                                       const StrategyRegistry& strategies = builtin_strategies());
}
