#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "common/Environment.h"

namespace scoof::robot {
    using adapter::Environment;

    // What the robot is asked to do, from its command line.
    struct RobotOptions final {
        std::string venue = "bybit";
        Environment environment = Environment::demo;
        bool confirm_mainnet = false;        // needed to trade real money
        bool cancel_foreign_orders = false;  // see VenueSettings
        std::optional<std::string> instrument{}; // an engine instrument id; the venue's default if not given
        std::string qty = "0.001";
        std::size_t fast = 9;
        std::size_t slow = 21;
        std::string bars = "1-MINUTE";
        std::chrono::seconds duration{0}; // until stopped if zero
        bool help = false;
    };

    inline constexpr std::string_view USAGE =
        "usage: scoof_robot [--venue bybit|okx] [--env demo|testnet|mainnet] [--confirm-mainnet] [--cancel-foreign-orders]\n"
        "                   [--instrument ID] [--qty QTY] [--fast N] [--slow N] [--bars SPEC] [--seconds N]\n"
        "  defaults: --venue bybit --env demo --qty 0.001 --fast 9 --slow 21 --bars 1-MINUTE, and the venue's instrument,\n"
        "            e.g. BTCUSDT-LINEAR.BYBIT or BTC-USDT-SWAP.OKX";

    // The options `args` give, the program's name not among them; why not, for an argument it
    // does not know, a value missing or not a number, or a slow period no longer than the fast.
    [[nodiscard]]
    std::expected<RobotOptions, std::string> parse_options(std::span<const std::string_view> args);
}
