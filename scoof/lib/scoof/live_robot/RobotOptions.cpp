#include "scoof/live_robot/RobotOptions.h"

#include <format>

#include "scoof/robot/WholeNumber.h"

namespace scoof::robot {
    std::expected<RobotOptions, OptionError> parse_options(const std::span<const std::string_view> args, const StrategyRegistry& strategies) {
        RobotOptions options;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const std::string_view arg = args[i];
            if (arg == "--help" || arg == "-h") {
                options.help = true;
                continue;
            }
            if (arg == "--confirm-mainnet") {
                options.confirm_mainnet = true;
                continue;
            }
            if (arg == "--quiet") {
                options.quiet = true;
                continue;
            }
            if (arg == "--cancel-foreign-orders") {
                options.cancel_foreign_orders = true;
                continue;
            }
            const auto strategy = take_strategy_option(args, i, options.strategy, strategies);
            if (!strategy) {
                return std::unexpected(strategy.error());
            }
            if (*strategy) {
                continue;
            }
            if (i + 1 == args.size()) {
                return std::unexpected(OptionError{OptionErrc::missing_value, std::format("{} needs a value, or is no option", arg)});
            }
            const std::string_view value = args[++i];
            if (arg == "--venue") {
                options.venue = value;
            } else if (arg == "--env") {
                const auto environment = adapter::parse_environment(value);
                if (!environment) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("--env {}: demo, testnet or mainnet", value)});
                }
                options.environment = *environment;
            } else if (arg == "--seconds") {
                const auto seconds = whole_number<std::int64_t>(value);
                if (!seconds || *seconds < 0) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("--seconds {}: a number of seconds", value)});
                }
                options.duration = std::chrono::seconds(*seconds);
            } else {
                return std::unexpected(OptionError{OptionErrc::unknown_option, std::format("{}: no such option", arg)});
            }
        }
        if (const auto checked = check(options.strategy, strategies); !checked) {
            return std::unexpected(checked.error());
        }
        return options;
    }
}
