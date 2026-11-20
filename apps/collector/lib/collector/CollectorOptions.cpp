#include "collector/CollectorOptions.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <optional>
#include <string_view>
#include <utility>

#include "cli/ArgScanner.h"
#include "cli/OptionValues.h"
#include "tools/net/HostPort.h"

namespace scoof::collector {
    namespace {
        // A name of --data's: what to_string(FeedData) calls it, "books" too. Bars are not
        // recorded, being made of the trades.
        std::optional<adapter::FeedData> data_of(const std::string_view name) {
            using adapter::FeedData;
            if (name == "books") {
                return FeedData::Book;
            }
            for (const FeedData data: {FeedData::Trades, FeedData::Quotes, FeedData::Book, FeedData::Funding, FeedData::Liquidations}) {
                if (name == to_string(data)) {
                    return data;
                }
            }
            return std::nullopt;
        }

        std::expected<std::vector<adapter::FeedData>, cli::OptionError> data_list(const std::string_view name, const std::string_view list) {
            constexpr std::string_view KINDS = "trades, quotes, book, funding, liquidations";
            const auto parts = cli::list(name, list, std::format("of {}", KINDS));
            if (!parts) {
                return std::unexpected(parts.error());
            }
            std::vector<adapter::FeedData> out;
            for (const std::string_view part: *parts) {
                const auto data = data_of(part);
                if (!data) {
                    return std::unexpected(cli::invalid(name, list, std::format("{} is none of {}", part, KINDS)));
                }
                if (!std::ranges::contains(out, *data)) {
                    out.push_back(*data);
                }
            }
            return out;
        }
    }

    std::expected<CollectorOptions, cli::OptionError> parse_collector_options(const std::span<const std::string_view> args) {
        // The longest run a deadline can be set for: timers count in nanoseconds, which overflow
        // past about 292 years.
        constexpr auto LONGEST = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::nanoseconds::max());
        constexpr auto DAY = std::chrono::minutes(std::chrono::days(1));
        constexpr std::string_view VALUED[] = {"--venue", "--instrument", "--data", "--out", "--period", "--stats", "--seconds", "--redis", "--redis-prefix", "--questdb", "--questdb-prefix"};
        CollectorOptions options;
        bool prefixed = false;       // --redis-prefix given
        bool quest_prefixed = false; // --questdb-prefix given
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
            const auto seconds = [&](const std::string_view what) { return cli::whole<std::int64_t>(*arg, *value, what, 0, LONGEST.count()); };
            // Each sets what it reads, or says why it cannot.
            std::expected<void, cli::OptionError> read;
            if (*arg == "--venue") {
                read = cli::parse_venue(*arg, *value).transform([&](const cli::Venue venue) { options.venue = venue; });
            } else if (*arg == "--instrument") {
                read = cli::add_once(options.instruments, *arg, *value, "an instrument id");
            } else if (*arg == "--data") {
                read = data_list(*arg, *value).transform([&](std::vector<adapter::FeedData> data) { options.data = std::move(data); });
            } else if (*arg == "--out") {
                read = cli::non_empty(*arg, *value, "a directory").transform([&](const std::string_view out) { options.out = out; });
            } else if (*arg == "--period") {
                read = cli::whole<std::int64_t>(*arg, *value, "a number of minutes that divides a day", 1, DAY.count())
                           .and_then([&](const std::int64_t minutes) -> std::expected<void, cli::OptionError> {
                               if (DAY.count() % minutes != 0) {
                                   return std::unexpected(cli::invalid(*arg, *value, "a number of minutes that divides a day"));
                               }
                               options.period = std::chrono::minutes(minutes);
                               return {};
                           });
            } else if (*arg == "--stats") {
                read = seconds("a number of seconds").transform([&](const std::int64_t every) { options.stats_every = std::chrono::seconds(every); });
            } else if (*arg == "--seconds") {
                read = seconds("a number of seconds").transform([&](const std::int64_t duration) { options.duration = std::chrono::seconds(duration); });
            } else if (*arg == "--redis") {
                const auto address = parse_host_port(*value);
                if (!address) {
                    read = std::unexpected(cli::invalid(*arg, *value, "a host, and perhaps :port"));
                } else {
                    options.redis_host = address->host;
                    if (!address->port.empty()) {
                        options.redis_port = address->port;
                    }
                }
            } else if (*arg == "--questdb") {
                const auto address = parse_host_port(*value);
                if (!address) {
                    read = std::unexpected(cli::invalid(*arg, *value, "a host, and perhaps :port"));
                } else {
                    options.questdb_host = address->host;
                    if (!address->port.empty()) {
                        options.questdb_port = address->port;
                    }
                }
            } else if (*arg == "--questdb-prefix") {
                read = cli::non_empty(*arg, *value, "a name").transform([&](const std::string_view prefix) {
                    options.questdb_prefix = prefix;
                    quest_prefixed = true;
                });
            } else {
                read = cli::non_empty(*arg, *value, "a name").transform([&](const std::string_view prefix) {
                    options.redis_prefix = prefix;
                    prefixed = true;
                });
            }
            if (!read) {
                return std::unexpected(std::move(read.error()));
            }
        }
        if (options.help) {
            return options;
        }
        if (prefixed && options.redis_host.empty()) {
            return std::unexpected(cli::OptionError{cli::OptionErrc::conflict, "--redis-prefix names Redis keys, but no --redis says where to write them"});
        }
        if (quest_prefixed && options.questdb_host.empty()) {
            return std::unexpected(cli::OptionError{cli::OptionErrc::conflict, "--questdb-prefix names QuestDB tables, but no --questdb says where to write them"});
        }
        return options;
    }
}
