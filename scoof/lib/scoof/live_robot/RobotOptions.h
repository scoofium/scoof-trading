#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "adapter/common/Environment.h"
#include "scoof/robot/OptionError.h"
#include "scoof/robot/StrategyOptions.h"
#include "scoof/strategy/BuiltinStrategies.h"
#include "scoof/strategy/StrategyRegistry.h"

namespace scoof::robot {
    using adapter::Environment;

    // What the robot is asked to do live, from its command line: what to trade, as a backtest
    // is asked too, and where and for how long.
    struct RobotOptions final {
        StrategyOptions strategy{}; // the instrument is the venue's default if not given
        std::string venue = "bybit";
        Environment environment = Environment::demo;
        bool confirm_mainnet = false;        // needed to trade real money
        bool cancel_foreign_orders = false;  // see VenueSettings
        std::chrono::seconds duration{0}; // until stopped if zero
        bool quiet = false;               // without the details: each bar the strategy takes
        bool help = false;
    };

    inline constexpr std::string_view USAGE =
        "usage: scoof_robot [--venue bybit|okx] [--env demo|testnet|mainnet] [--confirm-mainnet] [--cancel-foreign-orders]\n"
        "                   [--instrument ID] [--qty QTY] [--bars SPEC] [--venue-bars] [--strategy NAME] [the strategy's options]\n"
        "                   [--seconds N] [--quiet]\n"
        "  defaults: --venue bybit --env demo --qty 0.001 --bars 1-MINUTE, and the venue's instrument,\n"
        "            e.g. BTCUSDT-LINEAR.BYBIT or BTC-USDT-SWAP.OKX\n"
        "  --quiet leaves out what happens all the time, each bar the strategy takes\n"
        "  the bars are built from the instrument's trades, as scoof_backtest's are, so the averages warm up from live\n"
        "  bars; --venue-bars trades on the venue's own instead, warmed up from their history";

    // The options `args` give, the program's name not among them, a strategy of `strategies`
    // and its own among them; why not, for an argument it does not know, a value missing or
    // not a number, or what the strategy asked for refuses.
    [[nodiscard]]
    std::expected<RobotOptions, OptionError> parse_options(std::span<const std::string_view> args, const StrategyRegistry& strategies = builtin_strategies());
}
