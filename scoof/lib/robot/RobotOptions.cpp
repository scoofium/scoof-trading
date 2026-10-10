#include "RobotOptions.h"

#include <charconv>
#include <format>
#include <system_error>

namespace scoof::robot {
    namespace {
        // `text` as a whole number, all of it.
        template<typename N>
        std::optional<N> number(const std::string_view text) {
            N value{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (error != std::errc{} || end != text.data() + text.size()) {
                return std::nullopt;
            }
            return value;
        }
    }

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
            } else if (arg == "--instrument") {
                options.instrument = std::string(value);
            } else if (arg == "--qty") {
                options.qty = value;
            } else if (arg == "--bars") {
                options.bars = value;
            } else if (arg == "--fast" || arg == "--slow") {
                const auto period = number<std::size_t>(value);
                if (!period || *period == 0) {
                    return std::unexpected(std::format("{} {}: a period of bars", arg, value));
                }
                (arg == "--fast" ? options.fast : options.slow) = *period;
            } else if (arg == "--seconds") {
                const auto seconds = number<std::int64_t>(value);
                if (!seconds || *seconds < 0) {
                    return std::unexpected(std::format("--seconds {}: a number of seconds", value));
                }
                options.duration = std::chrono::seconds(*seconds);
            } else {
                return std::unexpected(std::format("{}: no such option", arg));
            }
        }
        if (options.slow <= options.fast) {
            return std::unexpected(std::format("the slow period, {}, must be longer than the fast one, {}", options.slow, options.fast));
        }
        return options;
    }
}
