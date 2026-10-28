#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <optional>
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
        // The Redis server to publish the trading to for a dashboard, none if the host is empty;
        // see robot/redis/RedisPublisher.h.
        std::string redis_host{};
        std::string redis_port = "6379";
        std::string redis_prefix = "scoof"; // the keys': name each robot sharing a server
        std::string log{};                  // a file to append the report to; the console's if empty
        bool help = false;
    };

    // The options, for a program's usage after its own name; the strategies' are the
    // registry's to list, see StrategyRegistry::usage().
    inline constexpr std::string_view USAGE =
        "  [--venue NAME] [--env demo|testnet|mainnet] [--confirm-mainnet] [--cancel-foreign-orders]\n"
        "  [--config FILE] [--seconds N] [--quiet] [--log FILE] [--redis HOST[:PORT]] [--redis-prefix NAME] [--reserve COIN=AMOUNT ...]\n"
        "  --config: the strategy and its parameters, a JSON file; without it, the first strategy at its fallbacks\n"
        "  defaults: --venue bybit --env demo, until stopped\n"
        "  --quiet leaves out what happens all the time, each bar a strategy takes\n"
        "  --log appends the report to FILE instead, each line with its UTC time; errors still show on the console\n"
        "  --redis publishes the fills, positions and equity to Redis (port 6379 by default), for a dashboard,\n"
        "          under keys starting with --redis-prefix (scoof by default)\n"
        "  --reserve keeps AMOUNT of COIN out of what the strategy takes for its own, as BTC=0.5: the account's\n"
        "            balance of a pair's base coin is its position, which the strategy closes when it stops";

    // The options `args` give, the program's name not among them, the strategy and its
    // parameters as the file --config names has them: what they are worth is told when the
    // plan is made of them. Why not, for an argument it does not know, a value missing or not
    // a number, or a strategy file that cannot be read.
    [[nodiscard]]
    std::expected<RobotOptions, OptionError> parse_options(std::span<const std::string_view> args);
}
