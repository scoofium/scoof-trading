#include "RobotOptions.h"

#include <format>

namespace scoof::robot {
    std::expected<RobotOptions, std::string> parse_options(const std::span<const std::string_view> args) {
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
            if (arg == "--cancel-foreign-orders") {
                options.cancel_foreign_orders = true;
                continue;
            }
            const auto strategy = take_strategy_option(args, i, options.strategy);
            if (!strategy) {
                return std::unexpected(strategy.error());
            }
            if (*strategy) {
                continue;
            }
            if (i + 1 == args.size()) {
                return std::unexpected(std::format("{} needs a value, or is no option", arg));
            }
            const std::string_view value = args[++i];
            if (arg == "--venue") {
                options.venue = value;
            } else if (arg == "--env") {
                const auto environment = adapter::parse_environment(value);
                if (!environment) {
                    return std::unexpected(std::format("--env {}: demo, testnet or mainnet", value));
                }
                options.environment = *environment;
            } else if (arg == "--seconds") {
                const auto seconds = whole_number<std::int64_t>(value);
                if (!seconds || *seconds < 0) {
                    return std::unexpected(std::format("--seconds {}: a number of seconds", value));
                }
                options.duration = std::chrono::seconds(*seconds);
            } else {
                return std::unexpected(std::format("{}: no such option", arg));
            }
        }
        if (const auto checked = check(options.strategy); !checked) {
            return std::unexpected(checked.error());
        }
        return options;
    }
}
