#include "robot/live/RobotOptions.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "robot/setup/OptionValue.h"
#include "tools/decimal/DecimalText.h"
#include "tools/decimal/FixedCast.h"
#include "tools/net/HostPort.h"
#include "tools/str/WholeNumber.h"

namespace scoof::robot {
    namespace {
        // "COIN=AMOUNT" as a reserve, the amount as written; nothing without a coin, or for an
        // amount that is no decimal, or is below zero.
        [[nodiscard]]
        std::optional<live::Reserve> reserve_of(const std::string_view text) {
            const auto equals = text.find('=');
            if (equals == std::string_view::npos || equals == 0) {
                return std::nullopt;
            }
            const auto amount = parse_decimal(text.substr(equals + 1));
            if (!amount || amount->raw() < 0) {
                return std::nullopt;
            }
            return live::Reserve{.currency = std::string(text.substr(0, equals)), .amount = fixed_cast<Money>(*amount)};
        }
    }

    std::expected<RobotOptions, OptionError> parse_options(const std::span<const std::string_view> args) {
        // The longest run a deadline can be set for: timers count in nanoseconds, which overflow
        // past about 292 years.
        constexpr auto LONGEST = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::nanoseconds::max());
        RobotOptions options;
        bool prefixed = false;  // --tsdb-prefix given
        bool no_market = false; // --tsdb-no-market given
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
            if (arg == "--tsdb-no-market") {
                options.tsdb_market = false;
                no_market = true;
                continue;
            }
            const auto strategy = take_strategy_option(args, i, options.strategy);
            if (!strategy) {
                return std::unexpected(strategy.error());
            }
            if (*strategy) {
                continue;
            }
            if (!has_value(args, i)) {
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
            } else if (arg == "--tsdb") {
                const auto address = parse_host_port(value);
                if (!address) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("--tsdb {}: a host, and perhaps :port", value)});
                }
                options.tsdb_host = address->host;
                if (!address->port.empty()) {
                    options.tsdb_port = address->port;
                }
            } else if (arg == "--tsdb-prefix") {
                if (value.empty()) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, "--tsdb-prefix: a name, not nothing"});
                }
                options.tsdb_prefix = value;
                prefixed = true;
            } else {
                return std::unexpected(OptionError{OptionErrc::unknown_option, std::format("{}: no such option", arg)});
            }
        }
        // Help is given whatever else is amiss of what was read: what goes together matters only to a run.
        if (options.help) {
            return options;
        }
        if (prefixed && options.tsdb_host.empty()) {
            return std::unexpected(OptionError{OptionErrc::conflict, "--tsdb-prefix names tables, but no --tsdb says where to write them"});
        }
        if (no_market && options.tsdb_host.empty()) {
            return std::unexpected(OptionError{OptionErrc::conflict, "--tsdb-no-market says what to write, but no --tsdb says where"});
        }
        return options;
    }
}
