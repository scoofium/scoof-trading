#pragma once

#include <expected>
#include <filesystem>
#include <string_view>

#include "robot/setup/OptionError.h"
#include "robot/setup/StrategyOptions.h"

namespace scoof::robot {
    // The strategy a JSON text asks for, and the parameters of its own:
    //
    //   {
    //     "strategy": "emacross",
    //     "params": { "instrument": "BTCUSDT-LINEAR.BYBIT", "qty": 0.001, "fast": 9, "venue-bars": false }
    //   }
    //
    // Both are optional: without "strategy" it is the first the program offers, and a parameter
    // not given is at its fallback. A parameter's value is a string, a number, taken as it is
    // written, so that 0.001 stays 0.001, or true or false. What the parameters are, and what
    // their values are worth, is the strategy's to say, when the plan is made of them.
    //
    // Why not: text that is not JSON, or not such an object: another key, a value of another
    // kind, a parameter given twice.
    [[nodiscard]]
    std::expected<StrategyOptions, OptionError> parse_strategy_json(std::string_view json);

    // parse_strategy_json() of the file at `path`; why not, as well, if it cannot be read.
    [[nodiscard]]
    std::expected<StrategyOptions, OptionError> read_strategy_file(const std::filesystem::path& path);
}
