#include "robot/live/RobotOptions.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "robot/setup/WholeNumber.h"
#include "tools/decimal/DecimalText.h"

namespace scoof::robot {
    namespace {
        // "COIN=AMOUNT" as a reserve, the amount as written; nothing without a coin, or for an
        // amount that is no decimal, or is below zero.
        std::optional<live::Reserve> reserve_of(const std::string_view text) {
            const auto equals = text.find('=');
            if (equals == std::string_view::npos || equals == 0) {
                return std::nullopt;
            }
            const auto amount = parse_decimal(text.substr(equals + 1));
            if (!amount || amount->raw() < 0) {
                return std::nullopt;
            }
            return live::Reserve{.currency = std::string(text.substr(0, equals)), .amount = Money<>(amount->raw(), amount->precision())};
        }

        // "HOST" or "HOST:PORT" as the host and the port, "" for none; "[ADDRESS]:PORT" for an
        // IPv6 address, which has colons of its own. Nothing for an empty host, or a port that
        // is no number from 1 to 65535.
        std::optional<std::pair<std::string_view, std::string_view>> redis_address(const std::string_view text) {
            std::string_view host = text;
            std::string_view port;
            if (text.starts_with('[')) {
                const auto close = text.find(']');
                if (close == std::string_view::npos || (close + 1 != text.size() && text[close + 1] != ':')) {
                    return std::nullopt;
                }
                host = text.substr(1, close - 1);
                port = close + 1 == text.size() ? std::string_view() : text.substr(close + 2);
                if (close + 1 != text.size() && port.empty()) {
                    return std::nullopt;
                }
            } else if (const auto colon = text.find(':'); colon != std::string_view::npos) {
                host = text.substr(0, colon);
                port = text.substr(colon + 1);
                if (port.empty()) {
                    return std::nullopt;
                }
            }
            if (host.empty()) {
                return std::nullopt;
            }
            if (!port.empty()) {
                const auto number = whole_number<std::uint32_t>(port);
                if (!number || *number == 0 || *number > 65535) {
                    return std::nullopt;
                }
            }
            return std::pair{host, port};
        }
    }

    std::expected<RobotOptions, OptionError> parse_options(const std::span<const std::string_view> args) {
        // The longest run a deadline can be set for: timers count in nanoseconds, which overflow
        // past about 292 years.
        constexpr auto LONGEST = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::nanoseconds::max());
        RobotOptions options;
        bool prefixed = false; // --redis-prefix given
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
            const auto strategy = take_strategy_option(args, i, options.strategy);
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
                if (!seconds || *seconds < 0 || *seconds > LONGEST.count()) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("--seconds {}: a number of seconds", value)});
                }
                options.duration = std::chrono::seconds(*seconds);
            } else if (arg == "--redis") {
                const auto address = redis_address(value);
                if (!address) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("--redis {}: a host, and perhaps :port", value)});
                }
                options.redis_host = address->first;
                if (!address->second.empty()) {
                    options.redis_port = address->second;
                }
            } else if (arg == "--log") {
                if (value.empty()) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, "--log: a file, not nothing"});
                }
                options.log = value;
            } else if (arg == "--reserve") {
                const auto reserve = reserve_of(value);
                if (!reserve) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("--reserve {}: a coin and an amount not below zero, as BTC=0.5", value)});
                }
                if (std::ranges::contains(options.reserves, reserve->currency, &live::Reserve::currency)) {
                    return std::unexpected(OptionError{OptionErrc::conflict, std::format("--reserve {}: {} is reserved already", value, reserve->currency)});
                }
                options.reserves.push_back(*reserve);
            } else if (arg == "--redis-prefix") {
                if (value.empty()) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, "--redis-prefix: a name, not nothing"});
                }
                options.redis_prefix = value;
                prefixed = true;
            } else {
                return std::unexpected(OptionError{OptionErrc::unknown_option, std::format("{}: no such option", arg)});
            }
        }
        if (prefixed && options.redis_host.empty()) {
            return std::unexpected(OptionError{OptionErrc::conflict, "--redis-prefix names Redis keys, but no --redis says where to write them"});
        }
        return options;
    }
}
