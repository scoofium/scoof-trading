#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "adapter/common/Environment.h"
#include "robot/setup/OptionError.h"
#include "robot/setup/StrategyOptions.h"
#include "robot/strategy/StrategyRegistry.h"

namespace scoof::robot {
    using adapter::Environment;

    // What the robot is asked to do live, from its command line: what to trade, as a backtest
    // is asked too, and where and for how long.
    struct RobotOptions final {
        StrategyOptions strategy{};
        std::string venue = "bybit";
        Environment environment = Environment::demo;
        bool confirm_mainnet = false;        // needed to trade real money
        bool cancel_foreign_orders = false;  // see VenueSettings
        std::chrono::seconds duration{0}; // until stopped if zero
        bool quiet = false;               // without the details: each bar the strategy takes
        bool help = false;
    };

    // The options, for a program's usage after its own name; the strategies' are the
    // registry's to list, see StrategyRegistry::usage().
    inline constexpr std::string_view USAGE =
        "  [--venue NAME] [--env demo|testnet|mainnet] [--confirm-mainnet] [--cancel-foreign-orders]\n"
        "  [--strategy NAME] [the strategy's options] [--seconds N] [--quiet]\n"
        "  defaults: --venue bybit --env demo, until stopped\n"
        "  --quiet leaves out what happens all the time, each bar a strategy takes";

    // The options `args` give, the program's name not among them, --strategy and the options of
    // the strategies of `strategies` among them, as given: what they are worth is told when
    // the plan is made of them. Why not, for an argument it does not know, or a value missing
    // or not a number.
    [[nodiscard]]
    std::expected<RobotOptions, OptionError> parse_options(std::span<const std::string_view> args, const StrategyRegistry& strategies);
}
