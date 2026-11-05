#include "robot/backtest/BacktestOptions.h"

#include <chrono>
#include <cstddef>
#include <format>
#include <optional>
#include <sstream>
#include <string>

#include "robot/setup/WholeNumber.h"

namespace scoof::robot {
    namespace {
        // The day `text` is, as 2026-10-01; nothing if it is none.
        std::optional<std::chrono::sys_days> day_of(const std::string_view text) {
            std::istringstream in{std::string(text)};
            // Read as a calendar date, and checked, rather than as sys_days: MSVC takes 2026-02-30
            // for sys_days too, as the second of March.
            std::chrono::year_month_day day;
            in >> std::chrono::parse("%F", day);
            if (!in || in.peek() != std::char_traits<char>::eof() || !day.ok()) {
                return std::nullopt;
            }
            return std::chrono::sys_days(day);
        }
    }

    std::expected<BacktestOptions, OptionError> parse_backtest_options(const std::span<const std::string_view> args) {
        BacktestOptions options;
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
            if ((arg == "--base" || arg == "--quote" || arg == "--price-precision" || arg == "--size-precision") && options.makes_instrument.empty()) {
                options.makes_instrument = arg;
            }
            if (arg == "--data") {
                options.data = std::string(value);
            } else if (arg == "--from" || arg == "--to") {
                const auto day = day_of(value);
                if (!day) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{} {}: a day, as 2026-10-01", arg, value)});
                }
                (arg == "--from" ? options.from : options.to) = *day;
            } else if (arg == "--trades") {
                options.trades.emplace_back(value);
            } else if (arg == "--quotes") {
                options.quotes.emplace_back(value);
            } else if (arg == "--books") {
                options.books.emplace_back(value);
            } else if (arg == "--funding") {
                options.funding.emplace_back(value);
            } else if (arg == "--instruments") {
                options.instruments.emplace_back(value);
            } else if (arg == "--touch-fills") {
                const auto touch = sim::parse_touch_fill(value);
                if (!touch) {
                    return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("--touch-fills {}: never, queue or always", value)});
                }
                options.touch = *touch;
            } else if (arg == "--out") {
                options.out = std::string(value);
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
        if (options.help) {
            return options;
        }
        if (!options.instruments.empty() && !options.makes_instrument.empty()) {
            return std::unexpected(OptionError{OptionErrc::conflict,
                                               std::format("{} makes an instrument, but --instruments gives the venue's own: one or the other", options.makes_instrument)});
        }
        const bool files = !options.trades.empty() || !options.quotes.empty() || !options.books.empty() || !options.funding.empty();
        if (options.data && files) {
            return std::unexpected(OptionError{OptionErrc::conflict, "--data finds the recording's files itself: no --trades, --quotes, --books or --funding with it"});
        }
        if ((options.from || options.to) && !options.data) {
            return std::unexpected(OptionError{OptionErrc::conflict, std::format("{} chooses the days of a recording: give one with --data", options.from ? "--from" : "--to")});
        }
        if (options.from && options.to && *options.to < *options.from) {
            return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("--to {:%F} is before --from {:%F}", *options.to, *options.from)});
        }
        if (!options.quotes.empty() && !options.books.empty()) {
            return std::unexpected(OptionError{OptionErrc::conflict, "--books make the quotes of their best bid and ask: no --quotes with them"});
        }
        if (!options.data && options.trades.empty() && options.quotes.empty() && options.books.empty()) {
            return std::unexpected(OptionError{OptionErrc::missing_option,
                                               "nothing to replay: give a recording with --data, or files with --trades, --quotes or --books"});
        }
        return options;
    }
}
