#pragma once

#include <chrono>
#include <concepts>
#include <csignal>
#include <expected>
#include <filesystem>
#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "adapter/common/feed/FeedData.h"
#include "adapter/common/feed/FeedOutage.h"
#include "adapter/common/feed/MarketFeedCallbacks.h"
#include "adapter/common/feed/MarketFeedStats.h"
#include "collector/CollectorErrc.h"
#include "collector/CollectorError.h"
#include "collector/MarketCollector.h"
#include "collector/MarketTap.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "model/domain/InstrumentId.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/instrument/Instruments.h"
#include "model/liquidation/Liquidation.h"
#include "output/report/Reporter.h"

namespace scoof::collector {
    // A venue's MarketFeed, as the recording uses it: Bybit's and OKX's alike.
    template<typename Feed>
    concept RecordableFeed = requires(Feed& feed, const Feed& view, const std::string_view id) {
        feed.start();
        feed.stop();
        { view.ready() } -> std::convertible_to<bool>;
        { view.stats() } -> std::convertible_to<const adapter::MarketFeedStats&>;
        { feed.subscribe_trades(id) } -> std::same_as<bool>;
        { feed.subscribe_quotes(id) } -> std::same_as<bool>;
        { feed.subscribe_book(id) } -> std::same_as<bool>;
        { feed.subscribe_funding(id) } -> std::same_as<bool>;
        { feed.subscribe_liquidations(id) } -> std::same_as<bool>;
    };

    // What to record, and for how long: CollectorOptions, the instruments resolved.
    struct RecordingPlan final {
        std::vector<std::string> instruments;
        std::vector<adapter::FeedData> data;
        std::chrono::seconds stats_every{0}; // none if zero
        std::chrono::seconds duration{0};    // until stopped if zero
        // How often to look whether the feed has loaded its instruments.
        std::chrono::milliseconds ready_poll = std::chrono::milliseconds(100);
    };

    // Saves beside the recording of `instrument`, in `directory`, the venue's instruments that
    // list it, as InstrumentPages kept them: what a backtest of the recording reads its
    // instrument from. The program's to give, as only it knows which of the venue's lists an
    // instrument is in.
    using SaveInstruments = std::function<std::expected<void, CollectorError>(const InstrumentId& instrument, const std::filesystem::path& directory)>;

    // The callbacks of a venue's MarketFeed that record what it hands on to `collector`, and to
    // `tap` after, if given, and say what goes wrong to `reporter`: outages above all, as what a
    // stream carried while it was down is missing from the files. `LoadError` is the venue's
    // InstrumentLoadError. All three must outlive the feed.
    template<typename LoadError>
    [[nodiscard]]
    adapter::MarketFeedCallbacks<LoadError> recording_callbacks(MarketCollector& collector, output::Reporter& reporter, MarketTap* tap = nullptr) {
        // Recorded, then tapped, if there is a tap.
        const auto both = [&collector, tap](const auto& item) {
            collector.record(item);
            if (tap != nullptr) {
                tap->take(item);
            }
        };
        return adapter::MarketFeedCallbacks<LoadError>{
            .on_quote = [both](const QuoteTick& quote) { both(quote); },
            .on_trade = [both](const TradeTick& trade) { both(trade); },
            .on_bar = {},
            .on_book = [both](const OrderBookDeltas& book) { both(book); },
            .on_funding = [both](const FundingRate& funding) { both(funding); },
            .on_liquidation = [both](const Liquidation& liquidation) { both(liquidation); },
            .on_refused = [&reporter](const std::string_view topic) { reporter.error("the venue has no {}: not recorded", topic); },
            .on_instrument_error = [&reporter](const LoadError& error) {
                reporter.error("loading the instruments failed, trying again: {}", error.detail);
            },
            .on_disconnected = [&reporter](const adapter::FeedOutage& outage) {
                reporter.error("stream {} lost at {} ms: its {} subscriptions record nothing until it is back", outage.stream, outage.since.count(),
                               outage.subscriptions.size());
            },
            .on_reconnected = [&reporter](const adapter::FeedOutage& outage) {
                const auto until = outage.until.value_or(outage.since);
                reporter.info("stream {} back at {} ms: {} ms missing from its recordings", outage.stream, until.count(), (until - outage.since).count());
            },
        };
    }

    // Records the market data `plan` asks for from `feed`, whose callbacks are
    // recording_callbacks() of `collector`, until SIGINT or SIGTERM, or the plan's duration.
    // Once the feed has loaded its instruments, from `instruments`, each instrument's data is
    // added to the collector, which then starts, and subscribed to; then every
    // `plan.stats_every` what was recorded is said, with the errors writing. Everything
    // recorded is written, and the files closed, before it returns. Each instrument's list
    // is saved beside its recording by `save`, if given, once the feed has loaded it; a list
    // that cannot be saved is told, and the recording goes on without it.
    //
    // 0 once stopped, all of it recorded; 1 if an instrument is not the venue's, or anything
    // failed to be written, or was dropped as the writer fell behind. Runs `context` on the calling thread.
    template<RecordableFeed Feed>
    int run_recording(const io::IOContext& context, Feed& feed, const Instruments& instruments, MarketCollector& collector, const RecordingPlan& plan,
                      output::Reporter& reporter, const SaveInstruments& save = {}) {
        const auto info = [&reporter](const std::string_view line) { reporter.info("{}", line); };
        const auto error = [&reporter](const std::string_view line) { reporter.error("{}", line); };
        bool failed = false;
        io::Timer waiting;
        io::Timer reporting;
        io::Timer deadline;
        const auto shutdown = [&] {
            waiting.cancel();
            reporting.cancel();
            feed.stop();
            context.stop();
        };
        const auto fail = [&](const CollectorError& why) {
            error(why.detail);
            failed = true;
            shutdown();
        };

        // What is said every plan.stats_every, and once more at the end.
        const auto report = [&] {
            const auto& feed_stats = feed.stats();
            const auto stats = collector.stats();
            info(std::format("{} trades, {} quotes, {} book updates, {} funding rates, {} liquidations received; {} written, {} dropped, {} failed; "
                             "{} disconnects, {} book resyncs",
                             feed_stats.trades, feed_stats.quotes, feed_stats.books, feed_stats.funding_rates, feed_stats.liquidations, stats.written, stats.dropped,
                             stats.failed,
                             feed_stats.disconnects, feed_stats.book_resyncs));
            for (const auto& written: collector.take_errors()) {
                error(std::format("writing failed: {}", written.detail));
            }
        };
        std::function<void()> report_again = [&] {
            report();
            reporting = context.after(plan.stats_every, report_again);
        };

        // Each instrument's data added, then the collector started, then the subscriptions made:
        // nothing arrives before the subscriptions, and the collector takes no writer once
        // started. Funding is a perpetual's alone, liquidations a contract's.
        const auto begin = [&]() -> std::expected<void, CollectorError> {
            std::vector<std::pair<const InstrumentSpec*, adapter::FeedData>> subscriptions;
            for (const std::string& id: plan.instruments) {
                const Instrument* instrument = instruments.find(id);
                if (instrument == nullptr) {
                    return std::unexpected(CollectorError{CollectorErrc::unknown_instrument, std::format("{}: the venue lists no such instrument", id)});
                }
                if (save) {
                    const InstrumentId& instrument_id = spec_of(*instrument).id();
                    if (const auto saved = save(instrument_id, collector.directory_of(instrument_id)); !saved) {
                        error(std::format("{}: its instrument is not saved with the recording, so a backtest needs it given: {}", id, saved.error().detail));
                    }
                }
                for (const adapter::FeedData data: plan.data) {
                    if (data == adapter::FeedData::Funding && !std::holds_alternative<CryptoPerpetual>(*instrument)) {
                        info(std::format("{}: no funding, as it is not a perpetual", id));
                        continue;
                    }
                    if (data == adapter::FeedData::Liquidations && std::holds_alternative<CurrencyPair>(*instrument)) {
                        info(std::format("{}: no liquidations, as it is not a contract", id));
                        continue;
                    }
                    if (auto added = collector.add(*instrument, data); !added) {
                        return std::unexpected(std::move(added.error()));
                    }
                    subscriptions.emplace_back(&spec_of(*instrument), data);
                }
            }
            collector.start();
            for (const auto& [spec, data]: subscriptions) {
                const std::string_view id = spec->id().value();
                bool subscribed = false;
                switch (data) {
                    case adapter::FeedData::Trades:       subscribed = feed.subscribe_trades(id); break;
                    case adapter::FeedData::Quotes:       subscribed = feed.subscribe_quotes(id); break;
                    case adapter::FeedData::Book:         subscribed = feed.subscribe_book(id); break;
                    case adapter::FeedData::Funding:      subscribed = feed.subscribe_funding(id); break;
                    case adapter::FeedData::Liquidations: subscribed = feed.subscribe_liquidations(id); break;
                    case adapter::FeedData::Bars:         break;
                }
                if (!subscribed) {
                    return std::unexpected(CollectorError{CollectorErrc::not_recordable, std::format("{} of {}: the feed does not give it", data, id)});
                }
                info(std::format("recording {} of {} to {}", data, id, collector.directory_of(spec->id()).string()));
            }
            return {};
        };
        std::function<void()> check_ready = [&] {
            if (!feed.ready()) {
                waiting = context.after(plan.ready_poll, check_ready);
                return;
            }
            if (auto begun = begin(); !begun) {
                fail(begun.error());
                return;
            }
            if (plan.stats_every.count() != 0) {
                reporting = context.after(plan.stats_every, report_again);
            }
        };

        auto signals = context.on_signals({SIGINT, SIGTERM}, [&](int) { shutdown(); });
        if (!signals) {
            error(std::format("catching SIGINT and SIGTERM: {}", signals.error().message()));
            return 1;
        }
        if (plan.duration.count() != 0) {
            deadline = context.after(plan.duration, shutdown);
        }
        feed.start();
        waiting = context.after(std::chrono::milliseconds(0), check_ready);
        context.run();
        deadline.cancel();

        // Whatever is queued is written, and every file closed and named, before the last word.
        if (auto closed = collector.close(); !closed) {
            error(std::format("closing the files failed: {}", closed.error().detail));
            failed = true;
        }
        report();
        if (collector.stats().failed != 0 || collector.stats().dropped != 0) {
            failed = true;
        }
        return failed ? 1 : 0;
    }
}
