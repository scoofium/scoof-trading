#pragma once

#include <chrono>
#include <cstdint>
#include <string_view>
#include <tuple>

#include "adapter/common/feed/MarketFeedStats.h"
#include "model/schema/Field.h"
#include "model/schema/Schema.h"
#include "recorder/MarketRecorderStats.h"

namespace scoof::recorder {
    // What a recording has come to at one time, since it started: what the feed received, what
    // the recorder made of it, and how often the feed's streams were lost. Counts only grow, so
    // a dashboard takes the rates of two of them; `dropped` or `failed` growing is data lost.
    struct RecorderCounters final {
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

        // The counters of `feed` and `recorder` at `ts`.
        [[nodiscard]]
        static RecorderCounters of(const std::chrono::milliseconds ts, const adapter::MarketFeedStats& feed, const MarketRecorderStats& recorder) noexcept {
            return RecorderCounters{
                .ts = ts,
                .trades = feed.trades,
                .quotes = feed.quotes,
                .book_updates = feed.books,
                .funding_rates = feed.funding_rates,
                .liquidations = feed.liquidations,
                .disconnects = feed.disconnects,
                .book_resyncs = feed.book_resyncs,
                .recorded = recorder.recorded,
                .unrecorded = recorder.unrecorded,
                .dropped = recorder.dropped,
                .written = recorder.written,
                .failed = recorder.failed,
            };
        }
    };
}

namespace scoof {
    // Written only: it is what the recorder counts, not what it reads.
    template<>
    struct Schema<recorder::RecorderCounters> {
        static constexpr std::string_view name = "recorder_counters";

        static constexpr std::tuple fields{
            Field{"ts", [](const recorder::RecorderCounters& counters) { return counters.ts; }},
            Field{"trades", [](const recorder::RecorderCounters& counters) { return counters.trades; }},
            Field{"quotes", [](const recorder::RecorderCounters& counters) { return counters.quotes; }},
            Field{"book_updates", [](const recorder::RecorderCounters& counters) { return counters.book_updates; }},
            Field{"funding_rates", [](const recorder::RecorderCounters& counters) { return counters.funding_rates; }},
            Field{"liquidations", [](const recorder::RecorderCounters& counters) { return counters.liquidations; }},
            Field{"disconnects", [](const recorder::RecorderCounters& counters) { return counters.disconnects; }},
            Field{"book_resyncs", [](const recorder::RecorderCounters& counters) { return counters.book_resyncs; }},
            Field{"recorded", [](const recorder::RecorderCounters& counters) { return counters.recorded; }},
            Field{"unrecorded", [](const recorder::RecorderCounters& counters) { return counters.unrecorded; }},
            Field{"dropped", [](const recorder::RecorderCounters& counters) { return counters.dropped; }},
            Field{"written", [](const recorder::RecorderCounters& counters) { return counters.written; }},
            Field{"failed", [](const recorder::RecorderCounters& counters) { return counters.failed; }},
        };
    };
}
