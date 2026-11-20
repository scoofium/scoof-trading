#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "adapter/common/feed/MarketFeedStats.h"
#include "collector/MarketCollectorStats.h"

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

        // Appends each counter's name and value, as a stream entry or a hash has them: `ts` in
        // milliseconds since the epoch, the counts in decimal.
        void add_fields(std::vector<std::string>& fields) const {
            const auto add = [&fields](const char* name, const std::uint64_t value) {
                fields.emplace_back(name);
                fields.push_back(std::to_string(value));
            };
            fields.emplace_back("ts");
            fields.push_back(std::to_string(ts.count()));
            add("trades", trades);
            add("quotes", quotes);
            add("book_updates", book_updates);
            add("funding_rates", funding_rates);
            add("liquidations", liquidations);
            add("disconnects", disconnects);
            add("book_resyncs", book_resyncs);
            add("recorded", recorded);
            add("unrecorded", unrecorded);
            add("dropped", dropped);
            add("written", written);
            add("failed", failed);
        }
    };
}
