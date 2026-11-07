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
#include "io/IOContext.h"
#include "io/Timer.h"
#include "model/domain/InstrumentId.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/instrument/Instruments.h"
#include "model/liquidation/Liquidation.h"
#include "recorder/MarketRecorder.h"
#include "recorder/RecorderErrc.h"
#include "recorder/RecorderError.h"
#include "recorder/RecorderLog.h"

namespace scoof::recorder {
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

    // What to record, and for how long: RecorderOptions, the instruments resolved.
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
    using SaveInstruments = std::function<std::expected<void, RecorderError>(const InstrumentId& instrument, const std::filesystem::path& directory)>;

    // The callbacks of a venue's MarketFeed that record what it hands on to `recorder`, and say
    // what goes wrong to `log`: outages above all, as what a stream carried while it was down
    // is missing from the files. `LoadError` is the venue's InstrumentLoadError. Both must
    // outlive the feed.
    template<typename LoadError>
    [[nodiscard]]
    adapter::MarketFeedCallbacks<LoadError> recording_callbacks(MarketRecorder& recorder, const RecorderLog& log) {
        const auto say = [](const std::function<void(std::string_view)>& to, const std::string& line) {
            if (to) {
                to(line);
            }
        };
        return adapter::MarketFeedCallbacks<LoadError>{
            .on_quote = [&recorder](const QuoteTick& quote) { recorder.record(quote); },
            .on_trade = [&recorder](const TradeTick& trade) { recorder.record(trade); },
            .on_bar = {},
            .on_book = [&recorder](const OrderBookDeltas& book) { recorder.record(book); },
            .on_funding = [&recorder](const FundingRate& funding) { recorder.record(funding); },
            .on_liquidation = [&recorder](const Liquidation& liquidation) { recorder.record(liquidation); },
            .on_refused = [&log, say](const std::string_view topic) { say(log.error, std::format("the venue has no {}: not recorded", topic)); },
            .on_instrument_error = [&log, say](const LoadError& error) {
                say(log.error, std::format("loading the instruments failed, trying again: {}", error.detail));
            },
            .on_disconnected = [&log, say](const adapter::FeedOutage& outage) {
                say(log.error, std::format("stream {} lost at {} ms: its {} subscriptions record nothing until it is back", outage.stream, outage.since.count(),
                                           outage.subscriptions.size()));
            },
            .on_reconnected = [&log, say](const adapter::FeedOutage& outage) {
                const auto until = outage.until.value_or(outage.since);
                say(log.info, std::format("stream {} back at {} ms: {} ms missing from its recordings", outage.stream, until.count(), (until - outage.since).count()));
            },
        };
    }

    // Records the market data `plan` asks for from `feed`, whose callbacks are
    // recording_callbacks() of `recorder`, until SIGINT or SIGTERM, or the plan's duration.
    // Once the feed has loaded its instruments, from `instruments`, each instrument's data is
    // added to the recorder, which then starts, and subscribed to; then every
    // `plan.stats_every` what was recorded is said, with the errors writing. Everything
    // recorded is written, and the files closed, before it returns. Each instrument's list
    // is saved beside its recording by `save`, if given, once the feed has loaded it; a list
    // that cannot be saved is told, and the recording goes on without it.
    //
    // 0 once stopped, all of it recorded; 1 if an instrument is not the venue's, or anything
    // failed to be written, or was dropped as the writer fell behind. Runs `context` on the calling thread.
    template<RecordableFeed Feed>
    int run_recording(const io::IOContext& context, Feed& feed, const Instruments& instruments, MarketRecorder& recorder, const RecordingPlan& plan,
                      const RecorderLog& log, const SaveInstruments& save = {}) {
        const auto info = [&](const std::string& line) {
            if (log.info) {
                log.info(line);
            }
        };
        const auto error = [&](const std::string& line) {
            if (log.error) {
                log.error(line);
            }
        };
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
        const auto fail = [&](const RecorderError& why) {
            error(why.detail);
            failed = true;
            shutdown();
        };

        // What is said every plan.stats_every, and once more at the end.
        const auto report = [&] {
            const auto& feed_stats = feed.stats();
            const auto stats = recorder.stats();
            info(std::format("{} trades, {} quotes, {} book updates, {} funding rates, {} liquidations received; {} written, {} dropped, {} failed; "
                             "{} disconnects, {} book resyncs",
                             feed_stats.trades, feed_stats.quotes, feed_stats.books, feed_stats.funding_rates, feed_stats.liquidations, stats.written, stats.dropped,
                             stats.failed,
                             feed_stats.disconnects, feed_stats.book_resyncs));
            for (const auto& written: recorder.take_errors()) {
                error(std::format("writing failed: {}", written.detail));
            }
        };
        std::function<void()> report_again = [&] {
            report();
            reporting = context.after(plan.stats_every, report_again);
        };

        // Each instrument's data added, then the recorder started, then the subscriptions made:
        // nothing arrives before the subscriptions, and the recorder takes no writer once
        // started. Funding is a perpetual's alone, liquidations a contract's.
        const auto begin = [&]() -> std::expected<void, RecorderError> {
            std::vector<std::pair<const InstrumentSpec*, adapter::FeedData>> subscriptions;
            for (const std::string& id: plan.instruments) {
                const Instrument* instrument = instruments.find(id);
                if (instrument == nullptr) {
                    return std::unexpected(RecorderError{RecorderErrc::unknown_instrument, std::format("{}: the venue lists no such instrument", id)});
                }
                if (save) {
                    const InstrumentId& instrument_id = spec_of(*instrument).id();
                    if (const auto saved = save(instrument_id, recorder.directory_of(instrument_id)); !saved) {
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
                    if (auto added = recorder.add(spec_of(*instrument), data); !added) {
                        return std::unexpected(std::move(added.error()));
                    }
                    subscriptions.emplace_back(&spec_of(*instrument), data);
                }
            }
            recorder.start();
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
                    return std::unexpected(RecorderError{RecorderErrc::not_recordable, std::format("{} of {}: the feed does not give it", data, id)});
                }
                info(std::format("recording {} of {} to {}", data, id, recorder.directory_of(spec->id()).string()));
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
        if (auto closed = recorder.close(); !closed) {
            error(std::format("closing the files failed: {}", closed.error().detail));
            failed = true;
        }
        report();
        if (recorder.stats().failed != 0 || recorder.stats().dropped != 0) {
            failed = true;
        }
        return failed ? 1 : 0;
    }
}
