#include "scoof/backtest_robot/BacktestOptions.h"

#include <cstddef>
#include <format>

#include "scoof/robot/WholeNumber.h"

namespace scoof::robot {
    std::expected<BacktestOptions, OptionError> parse_backtest_options(const std::span<const std::string_view> args, const StrategyRegistry& strategies) {
        BacktestOptions options;
        std::string_view made; // an option given that makes the instrument, when none is saved
        for (std::size_t i = 0; i < args.size(); ++i) {
            const std::string_view arg = args[i];
            if (arg == "--help" || arg == "-h") {
                options.help = true;
                continue;
            }
            if (arg == "--verbose") {
                options.verbose = true;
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
            if (arg == "--base" || arg == "--quote" || arg == "--price-precision" || arg == "--size-precision") {
                made = arg;
            }
            if (arg == "--trades") {
                options.trades.emplace_back(value);
            } else if (arg == "--instruments") {
                options.instruments.emplace_back(value);
            } else if (arg == "--base") {
                options.base = std::string(value);
            } else if (arg == "--quote") {
                options.quote = value;
            } else if (arg == "--deposit") {
                options.deposit = value;
            } else if (arg == "--price-precision" || arg == "--size-precision" || arg == "--slippage-ticks") {
                const auto number = whole_number<std::uint32_t>(value);
                if (!number) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{} {}: a number, not below zero", arg, value)});
                }
                (arg == "--price-precision" ? options.price_precision : arg == "--size-precision" ? options.size_precision : options.slippage_ticks) = *number;
            } else if (arg == "--maker-fee-ppm" || arg == "--taker-fee-ppm") {
                const auto fee = whole_number<std::int64_t>(value);
                if (!fee) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{} {}: millionths of the notional", arg, value)});
                }
                (arg == "--maker-fee-ppm" ? options.maker_fee_ppm : options.taker_fee_ppm) = *fee;
            } else if (arg == "--latency-ms") {
                const auto latency = whole_number<std::int64_t>(value);
                if (!latency || *latency < 0) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("--latency-ms {}: a number of milliseconds", value)});
                }
                options.latency = std::chrono::milliseconds(*latency);
            } else {
                return std::unexpected(OptionError{OptionErrc::unknown_option, std::format("{}: no such option", arg)});
            }
        }
        if (const auto checked = check(options.strategy, strategies); !checked) {
            return std::unexpected(checked.error());
        }
        if (options.strategy.venue_bars) {
            return std::unexpected(OptionError{OptionErrc::conflict, "--venue-bars: a backtest has no venue's bars, only those built from the trades"});
        }
        if (!options.instruments.empty() && !made.empty()) {
            return std::unexpected(OptionError{OptionErrc::conflict, std::format("{} makes an instrument, but --instruments gives the venue's own: one or the other", made)});
        }
        if (options.trades.empty() && !options.help) {
            return std::unexpected(OptionError{OptionErrc::missing_option, "no file of trades: give one with --trades"});
        }
        return options;
    }
}
