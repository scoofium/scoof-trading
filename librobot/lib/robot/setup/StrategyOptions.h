#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "robot/setup/OptionError.h"
#include "robot/strategy/StrategyRegistry.h"
#include "robot/strategy/StrategyValues.h"

namespace scoof::robot {
    // Which strategy the robot is asked to run, and with what options of its own, from a
    // command line: the options that mean the same live and in a backtest, taken by the one
    // parser, so that a backtest is asked for just as the live run it stands for. What the
    // options are, an instrument, a size, anything, is each strategy's to say; see
    // StrategyRegistry.
    struct StrategyOptions final {
        std::optional<std::string> strategy{}; // its name; the registry's first if not given
        StrategyValues params{};               // the strategy's own options, as given
    };

    inline constexpr std::string_view STRATEGY_USAGE = "[--strategy NAME] [the strategy's options]";

    // Takes the option at args[i], with its value if it has one, leaving `i` at the last
    // argument taken: true if it was --strategy, or an option of a strategy of `strategies`;
    // false, taking nothing, if it is not; why not, for a value missing.
    [[nodiscard]]
    std::expected<bool, OptionError> take_strategy_option(std::span<const std::string_view> args, std::size_t& i, StrategyOptions& options,
                                                          const StrategyRegistry& strategies);
}
