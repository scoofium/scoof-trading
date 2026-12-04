#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "adapter/bybit/feed/MarketFeedConfig.h"
#include "adapter/bybit/instrument/InstrumentLoadError.h"
#include "adapter/bybit/instrument/InstrumentLoader.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/bybit/protocol/msg/OrderBookUpdate.h"
#include "adapter/bybit/protocol/msg/Ticker.h"
#include "adapter/common/details/BarSubscriptions.h"
#include "adapter/common/details/FeedStartup.h"
#include "adapter/common/details/FeedStreams.h"
#include "adapter/common/feed/FeedData.h"
#include "adapter/common/feed/MarketFeedCallbacks.h"
#include "adapter/common/feed/MarketFeedStats.h"
#include "adapter/common/history/HistoryOutcome.h"
#include "adapter/common/history/HistoryQuery.h"
#include "adapter/common/rest/RestFetch.h"
#include "connect/io/IOContext.h"
#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/domain/Currencies.h"
#include "model/domain/Timestamp.h"
#include "model/instrument/Instruments.h"
#include "model/tick/TradeTick.h"

namespace scoof::adapter::bybit {
    namespace details {
        class HistoryLoader;
    }

    // What MarketFeed hands on, on the loop's thread.
    using MarketFeedCallbacks = adapter::MarketFeedCallbacks<InstrumentLoadError>;

    // Bybit's public market data as the model's: quotes from each symbol's depth-1 book, trades,
    // bars from closed klines, order books as their changes, and perpetuals' funding rates from
    // their tickers, live over its streams, and trades and bars of the past over its REST API. Keys are the engine's, made by Symbology: instrument ids for quotes and
    // trades, written bar types for bars.
    //
    // start() loads the instrument lists of the configured categories, trying again until it
    // succeeds, then connects a stream for each category subscribed to; subscriptions and
    // history requests made before then wait. Streams reconnect, and subscribe again, by
    // themselves.
    //
    // Not thread-safe: use it on the loop's thread, or while no thread runs the loop.
    class MarketFeed final {
    public:
        using Callbacks = MarketFeedCallbacks;

        // `instruments` and `currencies`, which the loaded lists go into, must outlive it.
        MarketFeed(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, MarketFeedConfig config, MarketFeedCallbacks callbacks);
        ~MarketFeed();

        MarketFeed(const MarketFeed&) = delete;
        MarketFeed& operator=(const MarketFeed&) = delete;

        void start();
        // Closes the streams, keeping the subscriptions for the next start().
        void stop();
        // Stops, forgets the subscriptions, and ends the history requests with HistoryErrc::cancelled.
        void reset();

        // Each returns false, changing nothing, for a key that is not a Bybit instrument of a
        // modelled category, or a bar type Bybit has no klines for. Subscriptions are counted:
        // as many unsubscribes as subscribes end one.
        [[nodiscard]]
        bool subscribe_quotes(std::string_view instrument_id);
        [[nodiscard]]
        bool unsubscribe_quotes(std::string_view instrument_id);
        [[nodiscard]]
        bool subscribe_trades(std::string_view instrument_id);
        [[nodiscard]]
        bool unsubscribe_trades(std::string_view instrument_id);
        [[nodiscard]]
        bool subscribe_bars(std::string_view bar_type);
        [[nodiscard]]
        bool unsubscribe_bars(std::string_view bar_type);

        // The order book of `instrument_id`, to MarketFeedConfig::book_depth levels, as
        // OrderBookDeltas: a snapshot, then the changes. A book found out of sync, by an update
        // out of order, is subscribed to again, for a new snapshot, as it is on reconnecting.
        // False too for a depth Bybit does not serve.
        [[nodiscard]]
        bool subscribe_book(std::string_view instrument_id);
        [[nodiscard]]
        bool unsubscribe_book(std::string_view instrument_id);

        // The funding rate of `instrument_id`, from its ticker ("tickers."), each time the rate
        // or the time it is charged at changes: the ticker is pushed a few times a second, for
        // its prices. Before the funding time the rate is Bybit's forecast; the next time
        // follows once it is charged. Linear and inverse contracts only: false for spot. A dated
        // future's ticker has no funding, so gives none.
        [[nodiscard]]
        bool subscribe_funding(std::string_view instrument_id);
        [[nodiscard]]
        bool unsubscribe_funding(std::string_view instrument_id);

        // The positions of `instrument_id` Bybit liquidates ("allLiquidation."), each as it
        // pushes it, every 500 ms when there are any; not all of them, as Bybit says, so a
        // sample. Linear and inverse contracts only: false for spot.
        [[nodiscard]]
        bool subscribe_liquidations(std::string_view instrument_id);
        [[nodiscard]]
        bool unsubscribe_liquidations(std::string_view instrument_id);

        // History, given to `done` once, oldest first, on the loop's thread; not if the feed is
        // destroyed first. Each returns false, without calling `done`, for a key as above.
        //
        // The closed bars of `bar_type` matching `query`, from Bybit's klines, which it pages
        // through 1000 at a time. Without a start or a limit, the latest 1000 at most.
        [[nodiscard]]
        bool request_bars(std::string_view bar_type, HistoryQuery query, HistoryDone<Bar> done);
        // Bybit keeps only the latest trades for this, 1000 of each instrument, 60 for spot: those
        // of `instrument_id` matching `query`.
        [[nodiscard]]
        bool request_trades(std::string_view instrument_id, HistoryQuery query, HistoryDone<TradeTick> done);

        // The instrument lists are loaded and the streams may connect.
        [[nodiscard]]
        bool ready() const noexcept {
            return _startup.ready();
        }

        [[nodiscard]]
        const MarketFeedStats& stats() const noexcept {
            return _stats;
        }

    private:
        struct Stream;

        // A bar type Bybit has klines for, kept for good, with what it is in Bybit's terms.
        struct KlineBars final {
            const BarType* type;
            BybitSymbol symbol; // views `type`
            scoof::bybit::KlineInterval interval;
            std::string topic;
        };
        [[nodiscard]]
        std::optional<KlineBars> kline_bars(const BarType* type) const;

        [[nodiscard]]
        bool change(std::string_view instrument_id, std::string_view topic_prefix, FeedData data, bool subscribe);
        [[nodiscard]]
        bool change_book(std::string_view instrument_id, bool subscribe);
        Stream& stream(scoof::bybit::Category category);
        void on_message(Stream& stream, std::string_view frame);
        void on_quote_book(Stream& stream, const scoof::bybit::OrderBookUpdate& update, LocalTime ts_local);
        void on_depth_book(Stream& stream, const scoof::bybit::OrderBookUpdate& update, LocalTime ts_local);
        void on_ticker(Stream& stream, const scoof::bybit::Ticker& ticker, LocalTime ts_local);
        // The spec of `symbol` in `category`; null if it is not loaded.
        const InstrumentSpec* loaded(scoof::bybit::Category category, std::string_view symbol) const;

        const io::IOContext& _context;
        Instruments& _instruments;
        MarketFeedConfig _config;
        MarketFeedCallbacks _callbacks;
        MarketFeedStats _stats;

        InstrumentLoader _loader;
        std::unique_ptr<details::HistoryLoader> _history;
        adapter::details::FeedStartup<InstrumentLoadError> _startup;
        adapter::details::FeedStreams<Stream, 4> _streams; // by category
        adapter::details::BarSubscriptions _bars;
    };
}
