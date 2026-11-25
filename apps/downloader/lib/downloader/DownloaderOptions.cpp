#include "downloader/DownloaderOptions.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <limits>
#include <string_view>
#include <utility>

#include "cli/ArgScanner.h"
#include "cli/OptionValues.h"

namespace scoof::downloader {
    namespace {
        // The bars `list` names, comma separated, each once. Only bars of a span of time and of
        // the last price: venues have no others, and only those have a number to a day.
        [[nodiscard]]
        std::expected<std::vector<BarSpecification>, cli::OptionError> bars_list(const std::string_view name, const std::string_view list) {
            const auto parts = cli::list(name, list, "bars, as 1-MINUTE-LAST");
            if (!parts) {
                return std::unexpected(parts.error());
            }
            std::vector<BarSpecification> out;
            for (const std::string_view part: *parts) {
                const auto spec = BarSpecification::from(part);
                if (!spec) {
                    return std::unexpected(cli::invalid(name, list, std::format("{} is no bars, as 1-MINUTE-LAST", part)));
                }
                if (!spec->is_time_aggregated() || spec->price_type() != PriceType::Last) {
                    return std::unexpected(cli::invalid(name, list, std::format("{} is not of a span of time and the last price", part)));
                }
                if (!std::ranges::contains(out, *spec)) {
                    out.push_back(*spec);
                }
            }
            return out;
        }
    }

    std::expected<DownloaderOptions, cli::OptionError> parse_downloader_options(const std::span<const std::string_view> args) {
        // The longest a timer can be set for: they count in nanoseconds, which overflow past
        // about 292 years.
        constexpr auto LONGEST = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::nanoseconds::max());
        constexpr std::string_view VALUED[] = {"--venue", "--instrument", "--bars", "--from", "--to", "--out", "--pace", "--retries"};
        DownloaderOptions options;
        bool from_given = false;
        cli::ArgScanner scanner(args);
        while (const auto arg = scanner.next()) {
            if (*arg == "--help" || *arg == "-h") {
                options.help = true;
                continue;
            }
            // Every other option takes a value.
            if (scanner.operand() || !std::ranges::contains(VALUED, *arg)) {
                return std::unexpected(scanner.unknown());
            }
            const auto value = scanner.value();
            if (!value) {
                return std::unexpected(value.error());
            }
            // Each sets what it reads, or says why it cannot.
            std::expected<void, cli::OptionError> read;
            if (*arg == "--venue") {
                read = cli::parse_venue(*arg, *value).transform([&](const cli::Venue venue) { options.venue = venue; });
            } else if (*arg == "--instrument") {
                read = cli::add_once(options.instruments, *arg, *value, "an instrument id");
            } else if (*arg == "--bars") {
                read = bars_list(*arg, *value).transform([&](std::vector<BarSpecification> bars) { options.bars = std::move(bars); });
            } else if (*arg == "--from") {
                read = cli::day(*arg, *value).transform([&](const std::chrono::sys_days day) {
                    options.from = day;
                    from_given = true;
                });
            } else if (*arg == "--to") {
                read = cli::day(*arg, *value).transform([&](const std::chrono::sys_days day) { options.to = day; });
            } else if (*arg == "--out") {
                read = cli::non_empty(*arg, *value, "a directory").transform([&](const std::string_view out) { options.out = out; });
            } else if (*arg == "--pace") {
                read = cli::whole<std::int64_t>(*arg, *value, "a number of milliseconds", 0, LONGEST.count()).transform([&](const std::int64_t pace) {
                    options.pace = std::chrono::milliseconds(pace);
                });
            } else {
                read = cli::whole<unsigned>(*arg, *value, "a number of times", 0, std::numeric_limits<unsigned>::max()).transform([&](const unsigned retries) {
                    options.retries = retries;
                });
            }
            if (!read) {
                return std::unexpected(std::move(read.error()));
            }
        }
        if (options.help) {
            return options;
        }
        if (!from_given) {
            return std::unexpected(cli::OptionError{cli::OptionErrc::missing_value, "--from: the first day to fetch must be given, as 2026-10-01"});
        }
        if (options.to && *options.to < options.from) {
            return std::unexpected(cli::OptionError{cli::OptionErrc::invalid_value, std::format("--to {:%F} is before --from {:%F}", *options.to, options.from)});
        }
        return options;
    }
}
