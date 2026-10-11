#include "StrategyOptions.h"

#include <format>

namespace scoof::robot {
    std::expected<bool, OptionError> take_strategy_option(const std::span<const std::string_view> args, std::size_t& i, StrategyOptions& options) {
        const std::string_view arg = args[i];
        if (arg == "--venue-bars") {
            options.venue_bars = true;
            return true;
        }
        if (arg != "--instrument" && arg != "--qty" && arg != "--bars" && arg != "--fast" && arg != "--slow") {
            return false;
        }
        if (i + 1 == args.size()) {
            return std::unexpected(OptionError{OptionErrc::missing_value, std::format("{} needs a value", arg)});
        }
        const std::string_view value = args[++i];
        if (arg == "--instrument") {
            options.instrument = std::string(value);
        } else if (arg == "--qty") {
            options.qty = value;
        } else if (arg == "--bars") {
            options.bars = value;
        } else {
            const auto period = whole_number<std::size_t>(value);
            if (!period || *period == 0) {
                return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{} {}: a period of bars", arg, value)});
            }
            (arg == "--fast" ? options.fast : options.slow) = *period;
        }
        return true;
    }

    std::expected<void, OptionError> check(const StrategyOptions& options) {
        if (options.slow <= options.fast) {
            return std::unexpected(OptionError{OptionErrc::conflict, std::format("the slow period, {}, must be longer than the fast one, {}", options.slow, options.fast)});
        }
        return {};
    }
}
