#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "robot/setup/OptionError.h"
#include "robot/strategy/StrategyValues.h"

namespace scoof::robot {
    // Which strategy the robot is asked to run, and with what parameters of its own: read from
    // a JSON file the command line names, see StrategyFile.h, the same file live and for a
    // backtest, so that a backtest is asked for just as the live run it stands for. What the
    // parameters are, an instrument, a size, anything, is each strategy's to say; see
    // StrategyRegistry.
    struct StrategyOptions final {
        std::optional<std::string> strategy{}; // its name; the registry's first if not given
        StrategyValues params{};               // the strategy's own parameters, as given
        std::optional<std::string> file{};     // the strategy file they were read from, if any
    };

    inline constexpr std::string_view STRATEGY_USAGE = "[--config FILE]";

    // Takes the option at args[i] if it is --config, reading the file it names into `options`,
    // and leaves `i` at the file's name: true then; false, taking nothing, for any other
    // argument. Why not: no file named (an option is none, see has_value()), a second --config,
    // or what read_strategy_file() says.
    [[nodiscard]]
    std::expected<bool, OptionError> take_strategy_option(std::span<const std::string_view> args, std::size_t& i, StrategyOptions& options);
}
