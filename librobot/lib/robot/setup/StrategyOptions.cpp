#include "robot/setup/StrategyOptions.h"

#include <utility>

#include "robot/setup/OptionValue.h"
#include "robot/setup/StrategyFile.h"

namespace scoof::robot {
    std::expected<bool, OptionError> take_strategy_option(const std::span<const std::string_view> args, std::size_t& i, StrategyOptions& options) {
        if (args[i] != "--config") {
            return false;
        }
        if (!has_value(args, i)) {
            return std::unexpected(OptionError{OptionErrc::missing_value, "--config needs the strategy's JSON file"});
        }
        // A file read before, even one that set nothing, as {} does.
        if (options.file) {
            return std::unexpected(OptionError{OptionErrc::conflict, "--config is given twice: one strategy is run"});
        }
        const std::string_view path = args[++i];
        auto read = read_strategy_file(path);
        if (!read) {
            return std::unexpected(std::move(read.error()));
        }
        options = std::move(*read);
        options.file = std::string(path);
        return true;
    }
}
