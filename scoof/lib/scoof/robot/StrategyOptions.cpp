#include "scoof/robot/StrategyOptions.h"

#include <format>

namespace scoof::robot {
    std::expected<bool, OptionError> take_strategy_option(const std::span<const std::string_view> args, std::size_t& i, StrategyOptions& options,
                                                          const StrategyRegistry& strategies) {
        const std::string_view arg = args[i];
        if (arg == "--venue-bars") {
            options.venue_bars = true;
            return true;
        }
        const bool own = arg.starts_with("--") && strategies.has_param(arg.substr(2));
        if (arg != "--instrument" && arg != "--qty" && arg != "--bars" && arg != "--strategy" && !own) {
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
        } else if (arg == "--strategy") {
            options.strategy = std::string(value);
        } else {
            options.params.set(arg.substr(2), value);
        }
        return true;
    }

    std::expected<const StrategyFactory*, OptionError> check(const StrategyOptions& options, const StrategyRegistry& strategies) {
        const StrategyFactory* strategy = options.strategy ? strategies.find(*options.strategy) : strategies.first();
        if (strategy == nullptr) {
            return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("--strategy {}: one of {}", options.strategy.value_or(""), strategies.names())});
        }
        for (const auto& [name, value]: options.params.given()) {
            if (!strategy->has_param(name)) {
                return std::unexpected(OptionError{OptionErrc::conflict, std::format("--{} is no option of the strategy {}", name, strategy->name)});
            }
        }
        if (const auto checked = strategy->check(options.params); !checked) {
            return std::unexpected(checked.error());
        }
        return strategy;
    }
}
