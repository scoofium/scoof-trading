#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "scoof/robot/OptionError.h"
#include "scoof/strategy/StrategyFactory.h"
#include "scoof/strategy/StrategyRegistry.h"
#include "scoof/strategy/StrategyValues.h"

namespace scoof::robot {
    // What the robot is asked to trade, and how, from a command line: the options that mean the
    // same live and in a backtest, taken by the one parser, so that a backtest is asked for
    // just as the live run it stands for. Which strategy trades it, and with what options of
    // its own, is among them; what those are is the strategy's to say, see StrategyRegistry.
    struct StrategyOptions final {
        std::optional<std::string> instrument{}; // an engine instrument id; the program's default if not given
        std::string qty = "0.001";
        std::string bars = "1-MINUTE";
        // The venue's own bars, instead of those the engine builds from the trades, which are
        // the same live and in a backtest; a backtest of ticks has no others. A venue's bars
        // come with history to warm up from, which the engine's do not.
        bool venue_bars = false;
        std::optional<std::string> strategy{}; // its name; the registry's first if not given
        StrategyValues params{};               // the strategy's own options, as given
    };

    inline constexpr std::string_view STRATEGY_USAGE = "[--instrument ID] [--qty QTY] [--bars SPEC] [--venue-bars] [--strategy NAME] [the strategy's options]";

    // Takes the option at args[i], with its value if it has one, leaving `i` at the last
    // argument taken: true if it was one of these, or an option of a strategy of `strategies`;
    // false, taking nothing, if it is not; why not, for a value missing.
    [[nodiscard]]
    std::expected<bool, OptionError> take_strategy_option(std::span<const std::string_view> args, std::size_t& i, StrategyOptions& options,
                                                          const StrategyRegistry& strategies);

    // The strategy `options` ask for, of `strategies`, once all are taken; why not: a strategy
    // there is none of, an option given that is another strategy's, or what the strategy says
    // of its own.
    [[nodiscard]]
    std::expected<const StrategyFactory*, OptionError> check(const StrategyOptions& options, const StrategyRegistry& strategies);
}
