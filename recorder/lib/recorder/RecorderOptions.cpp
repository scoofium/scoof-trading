#include "recorder/RecorderOptions.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <format>
#include <optional>
#include <ranges>

#include "tools/net/HostPort.h"

namespace scoof::recorder {
    namespace {
        // `text` as a whole number, nothing if it is not one, or has anything after it.
        std::optional<std::int64_t> whole_number(const std::string_view text) {
            std::int64_t value = 0;
            const auto [end, errc] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (errc != std::errc{} || end != text.data() + text.size() || text.empty()) {
                return std::nullopt;
            }
            return value;
        }

        // A name of --data's: what to_string(FeedData) calls it, "books" too. Bars are not
        // recorded, being made of the trades.
        std::optional<adapter::FeedData> data_of(const std::string_view name) {
            using adapter::FeedData;
            if (name == "books") {
                return FeedData::Book;
            }
            for (const FeedData data: {FeedData::Trades, FeedData::Quotes, FeedData::Book, FeedData::Funding}) {
                if (name == to_string(data)) {
                    return data;
                }
            }
            return std::nullopt;
        }

        std::expected<std::vector<adapter::FeedData>, RecorderError> data_list(const std::string_view list) {
            std::vector<adapter::FeedData> out;
            for (const auto part: std::views::split(list, ',')) {
                const std::string_view name(part.begin(), part.end());
                const auto data = data_of(name);
                if (!data) {
                    return std::unexpected(RecorderError{RecorderErrc::invalid_value, std::format("--data {}: {} is none of trades, quotes, book, funding", list, name)});
                }
                if (!std::ranges::contains(out, *data)) {
                    out.push_back(*data);
                }
            }
            return out;
        }
    }

    std::expected<RecorderOptions, RecorderError> parse_recorder_options(const std::span<const std::string_view> args) {
        // The longest run a deadline can be set for: timers count in nanoseconds, which overflow
        // past about 292 years.
        constexpr auto LONGEST = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::nanoseconds::max());
        constexpr auto DAY = std::chrono::minutes(std::chrono::days(1));
        RecorderOptions options;
        bool prefixed = false; // --redis-prefix given
        for (std::size_t i = 0; i < args.size(); ++i) {
            const std::string_view arg = args[i];
            if (arg == "--help" || arg == "-h") {
                options.help = true;
                continue;
            }
            if (i + 1 == args.size()) {
                return std::unexpected(RecorderError{RecorderErrc::missing_value, std::format("{} needs a value, or is no option", arg)});
            }
            const std::string_view value = args[++i];
            if (arg == "--venue") {
                options.venue = value;
            } else if (arg == "--instrument") {
                if (value.empty()) {
                    return std::unexpected(RecorderError{RecorderErrc::invalid_value, "--instrument: an instrument id, not nothing"});
                }
                if (std::ranges::contains(options.instruments, value)) {
                    return std::unexpected(RecorderError{RecorderErrc::conflict, std::format("--instrument {}: given already", value)});
                }
                options.instruments.emplace_back(value);
            } else if (arg == "--data") {
                auto data = data_list(value);
                if (!data) {
                    return std::unexpected(std::move(data.error()));
                }
                options.data = std::move(*data);
            } else if (arg == "--out") {
                if (value.empty()) {
                    return std::unexpected(RecorderError{RecorderErrc::invalid_value, "--out: a directory, not nothing"});
                }
                options.out = value;
            } else if (arg == "--period") {
                const auto minutes = whole_number(value);
                if (!minutes || *minutes <= 0 || *minutes > DAY.count() || DAY.count() % *minutes != 0) {
                    return std::unexpected(RecorderError{RecorderErrc::invalid_value, std::format("--period {}: a number of minutes that divides a day", value)});
                }
                options.period = std::chrono::minutes(*minutes);
            } else if (arg == "--stats") {
                const auto seconds = whole_number(value);
                if (!seconds || *seconds < 0 || *seconds > LONGEST.count()) {
                    return std::unexpected(RecorderError{RecorderErrc::invalid_value, std::format("--stats {}: a number of seconds", value)});
                }
                options.stats_every = std::chrono::seconds(*seconds);
            } else if (arg == "--seconds") {
                const auto seconds = whole_number(value);
                if (!seconds || *seconds < 0 || *seconds > LONGEST.count()) {
                    return std::unexpected(RecorderError{RecorderErrc::invalid_value, std::format("--seconds {}: a number of seconds", value)});
                }
                options.duration = std::chrono::seconds(*seconds);
            } else if (arg == "--redis") {
                const auto address = parse_host_port(value);
                if (!address) {
                    return std::unexpected(RecorderError{RecorderErrc::invalid_value, std::format("--redis {}: a host, and perhaps :port", value)});
                }
                options.redis_host = address->host;
                if (!address->port.empty()) {
                    options.redis_port = address->port;
                }
            } else if (arg == "--redis-prefix") {
                if (value.empty()) {
                    return std::unexpected(RecorderError{RecorderErrc::invalid_value, "--redis-prefix: a name, not nothing"});
                }
                options.redis_prefix = value;
                prefixed = true;
            } else {
                return std::unexpected(RecorderError{RecorderErrc::unknown_option, std::format("{}: no such option", arg)});
            }
        }
        if (prefixed && options.redis_host.empty()) {
            return std::unexpected(RecorderError{RecorderErrc::conflict, "--redis-prefix names Redis keys, but no --redis says where to write them"});
        }
        return options;
    }
}
