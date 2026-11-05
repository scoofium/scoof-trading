#include "downloader/DownloaderOptions.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <ranges>
#include <system_error>
#include <utility>

#include "tools/time/DayText.h"

namespace scoof::downloader {
    namespace {
        // `text` as a whole number, nothing if it is not one, or has anything after it.
        template<typename N>
        std::optional<N> whole_number(const std::string_view text) {
            N value{};
            const auto [end, errc] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (errc != std::errc{} || end != text.data() + text.size()) {
                return std::nullopt;
            }
            return value;
        }

        // The bars `list` names, comma separated, each once. Only bars of a span of time and of
        // the last price: venues have no others, and only those have a number to a day.
        std::expected<std::vector<BarSpecification>, DownloaderError> bars_list(const std::string_view list) {
            // Splitting nothing gives no parts, rather than an empty one, which would leave no bars.
            if (list.empty()) {
                return std::unexpected(DownloaderError{DownloaderErrc::invalid_value, "--bars: bars, as 1-MINUTE-LAST, not nothing"});
            }
            std::vector<BarSpecification> out;
            for (const auto part: std::views::split(list, ',')) {
                const std::string_view name(part.begin(), part.end());
                const auto spec = BarSpecification::from(name);
                if (!spec) {
                    return std::unexpected(DownloaderError{DownloaderErrc::invalid_value, std::format("--bars {}: {} is no bars, as 1-MINUTE-LAST", list, name)});
                }
                if (!spec->is_time_aggregated() || spec->price_type() != PriceType::Last) {
                    return std::unexpected(DownloaderError{DownloaderErrc::invalid_value, std::format("--bars {}: {} is not of a span of time and the last price", list, name)});
                }
                if (!std::ranges::contains(out, *spec)) {
                    out.push_back(*spec);
                }
            }
            return out;
        }
    }

    std::expected<DownloaderOptions, DownloaderError> parse_downloader_options(const std::span<const std::string_view> args) {
        // The longest a timer can be set for: they count in nanoseconds, which overflow past
        // about 292 years.
        constexpr auto LONGEST = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::nanoseconds::max());
        DownloaderOptions options;
        bool from_given = false;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const std::string_view arg = args[i];
            if (arg == "--help" || arg == "-h") {
                options.help = true;
                continue;
            }
            if (i + 1 == args.size()) {
                return std::unexpected(DownloaderError{DownloaderErrc::missing_value, std::format("{} needs a value, or is no option", arg)});
            }
            const std::string_view value = args[++i];
            if (arg == "--venue") {
                options.venue = value;
            } else if (arg == "--instrument") {
                if (value.empty()) {
                    return std::unexpected(DownloaderError{DownloaderErrc::invalid_value, "--instrument: an instrument id, not nothing"});
                }
                if (std::ranges::contains(options.instruments, value)) {
                    return std::unexpected(DownloaderError{DownloaderErrc::conflict, std::format("--instrument {}: given already", value)});
                }
                options.instruments.emplace_back(value);
            } else if (arg == "--bars") {
                auto bars = bars_list(value);
                if (!bars) {
                    return std::unexpected(std::move(bars.error()));
                }
                options.bars = std::move(*bars);
            } else if (arg == "--from" || arg == "--to") {
                const auto day = parse_day(value);
                if (!day) {
                    return std::unexpected(DownloaderError{DownloaderErrc::invalid_value, std::format("{} {}: a day, as 2026-10-01", arg, value)});
                }
                if (arg == "--from") {
                    options.from = *day;
                    from_given = true;
                } else {
                    options.to = *day;
                }
            } else if (arg == "--out") {
                if (value.empty()) {
                    return std::unexpected(DownloaderError{DownloaderErrc::invalid_value, "--out: a directory, not nothing"});
                }
                options.out = value;
            } else if (arg == "--pace") {
                const auto pace = whole_number<std::int64_t>(value);
                if (!pace || *pace < 0 || *pace > LONGEST.count()) {
                    return std::unexpected(DownloaderError{DownloaderErrc::invalid_value, std::format("--pace {}: a number of milliseconds", value)});
                }
                options.pace = std::chrono::milliseconds(*pace);
            } else if (arg == "--retries") {
                const auto retries = whole_number<unsigned>(value);
                if (!retries) {
                    return std::unexpected(DownloaderError{DownloaderErrc::invalid_value, std::format("--retries {}: a number of times", value)});
                }
                options.retries = *retries;
            } else {
                return std::unexpected(DownloaderError{DownloaderErrc::unknown_option, std::format("{}: no such option", arg)});
            }
        }
        if (options.help) {
            return options;
        }
        if (!from_given) {
            return std::unexpected(DownloaderError{DownloaderErrc::missing_value, "--from: the first day to fetch must be given, as 2026-10-01"});
        }
        if (options.to && *options.to < options.from) {
            return std::unexpected(DownloaderError{DownloaderErrc::invalid_value, std::format("--to {:%F} is before --from {:%F}", *options.to, options.from)});
        }
        return options;
    }
}
