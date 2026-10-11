#include "robot/setup/StrategyOptions.h"

#include <utility>

#include "robot/setup/StrategyFile.h"

namespace scoof::robot {
    std::expected<bool, OptionError> take_strategy_option(const std::span<const std::string_view> args, std::size_t& i, StrategyOptions& options) {
        if (args[i] != "--config") {
            return false;
        }
        if (i + 1 == args.size()) {
            return std::unexpected(OptionError{OptionErrc::missing_value, "--config needs the strategy's JSON file"});
        }
        if (options.strategy || !options.params.given().empty()) {
            return std::unexpected(OptionError{OptionErrc::conflict, "--config is given twice: one strategy is run"});
        }
        auto read = read_strategy_file(args[++i]);
        if (!read) {
            return std::unexpected(std::move(read.error()));
        }
        options = std::move(*read);
        return true;
    }
}
