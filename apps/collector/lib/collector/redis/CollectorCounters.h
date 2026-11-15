#pragma once

#include <chrono>
#include <cstdint>
#include <string_view>
#include <tuple>

#include "adapter/common/feed/MarketFeedStats.h"
#include "collector/MarketCollectorStats.h"
#include "model/schema/Field.h"
#include "model/schema/Schema.h"

namespace scoof::collector {
    // What a recording has come to at one time, since it started: what the feed received, what
    // the collector made of it, and how often the feed's streams were lost. Counts only grow, so
    // a dashboard takes the rates of two of them; `dropped` or `failed` growing is data lost.
    struct CollectorCounters final {
        std::chrono::milliseconds ts{};
        std::uint64_t trades = 0;
        std::uint64_t quotes = 0;
        std::uint64_t book_updates = 0;
        std::uint64_t funding_rates = 0;
        std::uint64_t liquidations = 0;
        std::uint64_t disconnects = 0;
        std::uint64_t book_resyncs = 0;
        std::uint64_t recorded = 0;
        std::uint64_t unrecorded = 0;
        std::uint64_t dropped = 0;
        std::uint64_t written = 0;
        std::uint64_t failed = 0;

        // The counters of `feed` and `collector` at `ts`.
        [[nodiscard]]
        static CollectorCounters of(const std::chrono::milliseconds ts, const adapter::MarketFeedStats& feed, const MarketCollectorStats& collector) noexcept {
            return CollectorCounters{
                .ts = ts,
                .trades = feed.trades,
                .quotes = feed.quotes,
                .book_updates = feed.books,
                .funding_rates = feed.funding_rates,
                .liquidations = feed.liquidations,
                .disconnects = feed.disconnects,
                .book_resyncs = feed.book_resyncs,
                .recorded = collector.recorded,
                .unrecorded = collector.unrecorded,
                .dropped = collector.dropped,
                .written = collector.written,
                .failed = collector.failed,
            };
        }
    };
}

namespace scoof {
    // Written only: it is what the collector counts, not what it reads.
    template<>
    struct Schema<collector::CollectorCounters> {
        static constexpr std::string_view name = "collector_counters";

        static constexpr std::tuple fields{
            Field{"ts", [](const collector::CollectorCounters& counters) { return counters.ts; }},
            Field{"trades", [](const collector::CollectorCounters& counters) { return counters.trades; }},
            Field{"quotes", [](const collector::CollectorCounters& counters) { return counters.quotes; }},
            Field{"book_updates", [](const collector::CollectorCounters& counters) { return counters.book_updates; }},
            Field{"funding_rates", [](const collector::CollectorCounters& counters) { return counters.funding_rates; }},
            Field{"liquidations", [](const collector::CollectorCounters& counters) { return counters.liquidations; }},
            Field{"disconnects", [](const collector::CollectorCounters& counters) { return counters.disconnects; }},
            Field{"book_resyncs", [](const collector::CollectorCounters& counters) { return counters.book_resyncs; }},
            Field{"recorded", [](const collector::CollectorCounters& counters) { return counters.recorded; }},
            Field{"unrecorded", [](const collector::CollectorCounters& counters) { return counters.unrecorded; }},
            Field{"dropped", [](const collector::CollectorCounters& counters) { return counters.dropped; }},
            Field{"written", [](const collector::CollectorCounters& counters) { return counters.written; }},
            Field{"failed", [](const collector::CollectorCounters& counters) { return counters.failed; }},
        };
    };
}
