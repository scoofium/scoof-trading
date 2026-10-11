#pragma once

#include <charconv>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include "robot/OptionError.h"

namespace scoof::robot {
    // What the robot is asked to trade, and how, from a command line: the options that mean the
    // same live and in a backtest, taken by the one parser, so that a backtest is asked for
    // just as the live run it stands for.
    struct StrategyOptions final {
        std::optional<std::string> instrument{}; // an engine instrument id; the program's default if not given
        std::string qty = "0.001";
        std::size_t fast = 9;
        std::size_t slow = 21;
        std::string bars = "1-MINUTE";
        // The venue's own bars, instead of those the engine builds from the trades, which are
        // the same live and in a backtest; a backtest of ticks has no others. A venue's bars
        // come with history to warm up from, which the engine's do not.
        bool venue_bars = false;
    };

    inline constexpr std::string_view STRATEGY_USAGE = "[--instrument ID] [--qty QTY] [--fast N] [--slow N] [--bars SPEC] [--venue-bars]";

    // Takes the option at args[i], with its value if it has one, leaving `i` at the last
    // argument taken: true if it was one of the strategy's, false, taking nothing, if it is
    // not; why not, for a value missing or wrong.
    [[nodiscard]]
    std::expected<bool, OptionError> take_strategy_option(std::span<const std::string_view> args, std::size_t& i, StrategyOptions& options);

    // Why `options` cannot be traded as they are, all taken: a slow period no longer than the
    // fast.
    [[nodiscard]]
    std::expected<void, OptionError> check(const StrategyOptions& options);

    // `text` as a whole number, all of it: what the programs' option parsers read numbers with.
    template<typename N>
    [[nodiscard]]
    std::optional<N> whole_number(const std::string_view text) {
        N value{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc{} || end != text.data() + text.size()) {
            return std::nullopt;
        }
        return value;
    }
}
