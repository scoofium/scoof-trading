#pragma once

#include <chrono>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "adapter/common/Environment.h"
#include "live/venue/Reserve.h"
#include "robot/setup/OptionError.h"
#include "robot/setup/StrategyOptions.h"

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
        std::vector<live::Reserve> reserves{}; // the account's coins that are not the strategies', one a currency
        std::chrono::seconds duration{0}; // until stopped if zero
        bool quiet = false;               // without the details: each bar the strategy takes
        std::string log{};                // a file to append the report to; the console's if empty
        // The QuestDB to write the market data, orders and positions to, none if the host is
        // empty; see robot/quest/QuestWriter.h.
        std::string questdb_host{};
        std::string questdb_port = "9000";
        std::string questdb_prefix{}; // before each table's name: name each robot sharing a server
        bool help = false;
    };

    // The options, for a program's usage after its own name; the strategies' are the
    // registry's to list, see StrategyRegistry::usage().
    inline constexpr std::string_view USAGE =
        "  [--venue NAME] [--env demo|testnet|mainnet] [--confirm-mainnet] [--cancel-foreign-orders]\n"
        "  [--config FILE] [--seconds N] [--quiet] [--log FILE] [--reserve COIN=AMOUNT ...]\n"
        "  [--questdb HOST[:PORT]] [--questdb-prefix NAME]\n"
        "  --config: the strategy and its parameters, a JSON file; without it, the first strategy at its fallbacks\n"
        "  defaults: --venue bybit --env demo, until stopped\n"
        "  --quiet leaves out what happens all the time, each bar a strategy takes\n"
        "  --log appends the report to FILE instead, each line with its UTC time; errors still show on the console\n"
        "  --reserve keeps AMOUNT of COIN out of what the strategy takes for its own, as BTC=0.5: the account's\n"
        "            balance of a pair's base coin is its position, which the strategy closes when it stops\n"
        "  --questdb writes the market data, orders and positions to QuestDB over HTTP (port 9000 by default),\n"
        "            to tables it makes, each named after --questdb-prefix if given, as demo_trades";

    // The options `args` give, the program's name not among them, the strategy and its
    // parameters as the file --config names has them: what they are worth is told when the
    // plan is made of them. Why not, for an argument it does not know, a value missing or not
    // a number, or a strategy file that cannot be read.
    [[nodiscard]]
    std::expected<RobotOptions, OptionError> parse_options(std::span<const std::string_view> args);
}
