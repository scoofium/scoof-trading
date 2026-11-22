#pragma once

#include <chrono>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "adapter/common/feed/FeedData.h"
#include "cli/OptionError.h"
#include "cli/Venue.h"

namespace scoof::collector {
    // What the collector is asked to record, from its command line.
    struct CollectorOptions final {
        cli::Venue venue = cli::Venue::bybit;
        // The instruments, by their ids; the venue's default if none is given.
        std::vector<std::string> instruments{};
        // What is recorded of each, in order, each once. Funding only of perpetuals,
        // liquidations only of contracts.
        std::vector<adapter::FeedData> data{adapter::FeedData::Trades, adapter::FeedData::Quotes, adapter::FeedData::Book, adapter::FeedData::Funding,
                                            adapter::FeedData::Liquidations};
        std::filesystem::path out = "recordings";
        std::chrono::minutes period = std::chrono::hours(1); // of each file
        std::chrono::seconds stats_every = std::chrono::minutes(1); // none if zero
        std::chrono::seconds duration{0}; // until stopped if zero
        // The Redis server to write how the recording goes to, for a dashboard, none if the host
        // is empty; see collector/redis/CollectorPublisher.h.
        std::string redis_host{};
        std::string redis_port = "6379";
        std::string redis_prefix = "collector"; // the keys': name each collector sharing a server
        // The time-series database to write what is recorded to as well, none if the host is empty;
        // see collector/tsdb/TsdbTap.h.
        std::string tsdb_host{};
        std::string tsdb_port = "9000";
        std::string tsdb_prefix{}; // before each table's name: name each collector sharing a server
        bool help = false;
    };

    // The options, for a program's usage after its own name.
    inline constexpr std::string_view COLLECTOR_USAGE =
        "  [--venue NAME] [--instrument ID ...] [--data LIST] [--out DIR] [--period MINUTES] [--stats SECONDS] [--seconds N]\n"
        "  [--redis HOST[:PORT]] [--redis-prefix NAME] [--tsdb HOST[:PORT]] [--tsdb-prefix NAME]\n"
        "  defaults: --venue bybit, its default instrument, --data trades,quotes,book,funding,liquidations --out recordings\n"
        "            --period 60 --stats 60, until stopped\n"
        "  --instrument, given again, records another instrument too\n"
        "  --data: of trades, quotes, book, funding, liquidations, comma separated; funding is recorded of perpetuals\n"
        "         only, liquidations of contracts only, and only those the venue pushes, which may not be all\n"
        "  --out: a directory of each instrument's under it, a file in it each --period of each data, as\n"
        "         BTCUSDT-LINEAR.BYBIT/BTCUSDT-LINEAR_trades_20261101_10.parquet; .part until complete; the venue's\n"
        "         instruments list beside them, each run's as instruments_<YYYYMMDD_HHMM>_1.json, so that\n"
        "         scoof_backtest --data DIR replays it as the venue listed it then\n"
        "  --period: minutes each file covers, that divide a day; --stats: how often to say what was recorded, 0 never\n"
        "  --redis: writes how the recording goes to Redis (port 6379 by default), for a dashboard: a heartbeat\n"
        "         that expires when the collector is gone, how fresh each instrument's data is, and the counters,\n"
        "         under keys starting with --redis-prefix (collector by default)\n"
        "  --tsdb: writes what is recorded to a time-series database too, by ILP over HTTP (QuestDB's port 9000\n"
        "         by default), to tables it makes, each named after --tsdb-prefix if given, as rec_trades; books\n"
        "         as their top levels";

    // The options `args` give, the program's name not among them. Why not, for an argument it
    // does not know, a value missing or not what its option takes, or --redis-prefix without
    // --redis, or --tsdb-prefix without --tsdb; with --help, only for what cannot be read at all, as nothing is to be recorded.
    [[nodiscard]]
    std::expected<CollectorOptions, cli::OptionError> parse_collector_options(std::span<const std::string_view> args);
}
