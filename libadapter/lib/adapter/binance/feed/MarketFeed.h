#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "adapter/binance/feed/MarketFeedConfig.h"
#include "adapter/binance/feed/MarketRoute.h"
#include "adapter/binance/instrument/InstrumentLoadError.h"
#include "adapter/binance/instrument/InstrumentLoader.h"
#include "adapter/binance/instrument/Symbology.h"
#include "adapter/binance/protocol/msg/DepthUpdate.h"
#include "adapter/binance/protocol/msg/MarkPrice.h"
#include "adapter/common/details/BarSubscriptions.h"
#include "adapter/common/details/FeedStartup.h"
#include "adapter/common/details/FeedStreams.h"
#include "adapter/common/feed/FeedData.h"
#include "adapter/common/feed/MarketFeedCallbacks.h"
#include "adapter/common/feed/MarketFeedStats.h"
#include "adapter/common/history/HistoryOutcome.h"
#include "adapter/common/history/HistoryQuery.h"
#include "adapter/common/rest/RestFetch.h"
#include "connect/https/message/HttpsResult.h"
#include "connect/io/IOContext.h"
#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/domain/Currencies.h"
#include "model/domain/Timestamp.h"
#include "model/instrument/Instruments.h"
#include "model/tick/TradeTick.h"
#include "tools/str/CString.h"

namespace scoof::adapter::binance {
    namespace details {
        class HistoryLoader;
    }

    // What MarketFeed hands on, on the loop's thread.
    using MarketFeedCallbacks = adapter::MarketFeedCallbacks<InstrumentLoadError>;

    // Binance's USDⓈ-M market data as the model's: quotes from each contract's best levels
    // ("@bookTicker"), trades as Binance aggregates them ("@aggTrade", as its futures stream no
    // single trades), bars from closed klines, order books as a snapshot over REST then their
    // changes ("@depth"), funding rates from the mark prices ("@markPrice") and liquidations
    // ("@forceOrder"), live over its streams, and trades and bars of the past over its REST API.
    // Keys are the engine's, made by Symbology: instrument ids for quotes and trades, written
    // bar types for bars.
    //
    // start() loads the contracts, trying again until it succeeds, then connects a stream for
    // each route subscribed to: the books' and the rest's; subscriptions and history requests
    // made before then wait. Streams reconnect, and subscribe again, by themselves.
    //
    // Not thread-safe: use it on the loop's thread, or while no thread runs the loop.
    class MarketFeed final {
    public:
        using Callbacks = MarketFeedCallbacks;

        // `instruments` and `currencies`, which the loaded list goes into, must outlive it.
        MarketFeed(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, MarketFeedConfig config, MarketFeedCallbacks callbacks);
        ~MarketFeed();

        MarketFeed(const MarketFeed&) = delete;
        MarketFeed& operator=(const MarketFeed&) = delete;

        void start();
        // Closes the streams, keeping the subscriptions for the next start().
        void stop();
        // Stops, forgets the subscriptions, and ends the history requests with HistoryErrc::cancelled.
        void reset();

        // Each returns false, changing nothing, for a key that is not a Binance USDⓈ-M
        // instrument, or a bar type Binance has no klines for. Subscriptions are counted: as many
        // unsubscribes as subscribes end one. Binance takes a stream of a symbol it has not,
        // sending it nothing, so none is refused.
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

        // The order book of `instrument_id` as OrderBookDeltas: a snapshot of
        // MarketFeedConfig::book_depth levels, fetched once its changes flow, then the changes,
        // each numbered by the last update it holds. A book found out of sync, by a change that
        // does not follow the one before, as on reconnecting, starts again from a new snapshot.
        // False too for a depth Binance does not serve.
        [[nodiscard]]
        bool subscribe_book(std::string_view instrument_id);
        [[nodiscard]]
        bool unsubscribe_book(std::string_view instrument_id);

        // The funding rate of `instrument_id`, from its mark price, pushed every second, each
        // time the rate or the time it is charged at changes. Before the funding time the rate is
        // Binance's estimate. A dated future has no funding, so gives none.
        [[nodiscard]]
        bool subscribe_funding(std::string_view instrument_id);
        [[nodiscard]]
        bool unsubscribe_funding(std::string_view instrument_id);

        // The positions of `instrument_id` Binance liquidates, as the orders it places to: the
        // largest of each second, so a sample.
        [[nodiscard]]
        bool subscribe_liquidations(std::string_view instrument_id);
        [[nodiscard]]
        bool unsubscribe_liquidations(std::string_view instrument_id);

        // History, given to `done` once, oldest first, on the loop's thread; not if the feed is
        // destroyed first. Each returns false, without calling `done`, for a key as above.
        //
        // The closed bars of `bar_type` matching `query`, from Binance's klines, which it pages
        // through 1500 at a time. Without a start or a limit, the latest 1500 at most.
        [[nodiscard]]
        bool request_bars(std::string_view bar_type, HistoryQuery query, HistoryDone<Bar> done);
        // Of the latest 1000 aggregate trades of `instrument_id`, those matching `query`.
        [[nodiscard]]
        bool request_trades(std::string_view instrument_id, HistoryQuery query, HistoryDone<TradeTick> done);

        // The contracts are loaded and the streams may connect.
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
        struct DepthBook;

        // A bar type Binance has klines for, kept for good, with what it is in Binance's terms.
        struct KlineBars final {
            const BarType* type;
            std::string_view symbol; // views `type`
            std::string stream;
        };
        [[nodiscard]]
        std::optional<KlineBars> kline_bars(const BarType* type) const;

        [[nodiscard]]
        bool change(std::string_view instrument_id, MarketRoute route, std::string (*stream_of)(std::string_view), FeedData data, bool subscribe);
        [[nodiscard]]
        bool change_book(std::string_view instrument_id, bool subscribe);
        Stream& stream(MarketRoute route);
        void on_message(Stream& stream, std::string_view frame);
        void on_depth(Stream& stream, const scoof::binance::DepthUpdate& update, LocalTime ts_local);
        void on_mark_price(Stream& stream, const scoof::binance::MarkPrice& mark, LocalTime ts_local);
        // Fetches the snapshot of `symbol`'s book, whose changes have begun to come.
        void fetch_snapshot(const CString<>& symbol, DepthBook& book);
        void on_snapshot(const CString<>& symbol, std::uint64_t fetch, const https::HttpsResult& result);
        // Hands on `update`, a change of the book, unless it does not fit the instrument; false
        // then, as the book misses it.
        [[nodiscard]]
        bool deliver_change(const scoof::binance::DepthUpdate& update, LocalTime ts_local);
        // The spec of `symbol`; null if it is not loaded.
        const InstrumentSpec* loaded(std::string_view symbol) const;

        const io::IOContext& _context;
        RestFetch _fetch;
        Instruments& _instruments;
        MarketFeedConfig _config;
        MarketFeedCallbacks _callbacks;
        MarketFeedStats _stats;

        InstrumentLoader _loader;
        std::unique_ptr<details::HistoryLoader> _history;
        adapter::details::FeedStartup<InstrumentLoadError> _startup;
        adapter::details::FeedStreams<Stream, 2> _streams; // by route
        adapter::details::BarSubscriptions _bars;
        std::uint64_t _snapshot_fetches = 0;          // the last's number, which its book keeps
        std::shared_ptr<char> _alive = std::make_shared<char>(); // the snapshots' fetches hold it weakly
    };
}
