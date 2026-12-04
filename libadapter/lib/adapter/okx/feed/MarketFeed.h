#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "adapter/common/details/BarSubscriptions.h"
#include "adapter/common/details/FeedStartup.h"
#include "adapter/common/details/FeedStreams.h"
#include "adapter/common/feed/FeedData.h"
#include "adapter/common/feed/MarketFeedCallbacks.h"
#include "adapter/common/feed/MarketFeedStats.h"
#include "adapter/common/history/HistoryOutcome.h"
#include "adapter/common/history/HistoryQuery.h"
#include "adapter/common/rest/RestFetch.h"
#include "adapter/okx/feed/MarketFeedConfig.h"
#include "adapter/okx/feed/StreamKind.h"
#include "adapter/okx/instrument/InstrumentLoadError.h"
#include "adapter/okx/instrument/InstrumentLoader.h"
#include "adapter/okx/protocol/msg/BookUpdate.h"
#include "connect/io/IOContext.h"
#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/domain/Currencies.h"
#include "model/domain/Timestamp.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/Instruments.h"
#include "model/tick/TradeTick.h"

namespace scoof::adapter::okx {
    namespace details {
        class HistoryLoader;
    }

    // What MarketFeed hands on, on the loop's thread.
    using MarketFeedCallbacks = adapter::MarketFeedCallbacks<InstrumentLoadError>;

    // OKX's public market data as the model's: quotes from each instrument's best bid and ask
    // ("bbo-tbt"), every trade ("trades-all"), bars from closed candles, order books as their
    // changes, and swaps' funding rates ("funding-rate"), live over its streams, and trades and bars of the past over its REST API. Keys are the engine's, made by
    // Symbology: instrument ids for quotes and trades, written bar types for bars. Sizes of
    // contracts are in the base currency, see ContractSizing.h.
    //
    // start() loads the instrument lists of the configured types, trying again until it
    // succeeds, then connects the streams subscribed to; subscriptions and history requests made
    // before then wait. Streams reconnect, and subscribe again, by themselves.
    //
    // Not thread-safe: use it on the loop's thread, or while no thread runs the loop.
    class MarketFeed final {
    public:
        using Callbacks = MarketFeedCallbacks;

        // The registries, which the loaded lists go into, must outlive it.
        MarketFeed(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, MarketFeedConfig config,
                   MarketFeedCallbacks callbacks);
        ~MarketFeed();

        MarketFeed(const MarketFeed&) = delete;
        MarketFeed& operator=(const MarketFeed&) = delete;

        void start();
        // Closes the streams, keeping the subscriptions for the next start().
        void stop();
        // Stops, forgets the subscriptions, and ends the history requests with HistoryErrc::cancelled.
        void reset();

        // Each returns false, changing nothing, for a key that is not an OKX instrument id, or a
        // bar type OKX has no candles for. Subscriptions are counted: as many unsubscribes as
        // subscribes end one.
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

        // The order book of `instrument_id`, from MarketFeedConfig::book_depth's channel, as
        // OrderBookDeltas: a snapshot, then the changes. A book found out of sync, by an update
        // whose prevSeqId is not the last seqId, is subscribed to again, for a new snapshot, as
        // it is on reconnecting. False too for "bbo-tbt", the quotes' channel.
        [[nodiscard]]
        bool subscribe_book(std::string_view instrument_id);
        [[nodiscard]]
        bool unsubscribe_book(std::string_view instrument_id);

        // The funding rate of `instrument_id`, the current period's, each time it or the time it
        // is charged at changes: OKX pushes it every 30 to 90 seconds, changed or not. Without
        // a mark price, which OKX's channel has not. Perpetual swaps only: false for any other
        // instrument, whose id does not end in "-SWAP".
        [[nodiscard]]
        bool subscribe_funding(std::string_view instrument_id);
        [[nodiscard]]
        bool unsubscribe_funding(std::string_view instrument_id);

        // The positions of `instrument_id` OKX liquidates, each as it pushes it; not all of
        // them, so a sample. OKX's channel ("liquidation-orders") is of every instrument of a
        // type, so one subscription is made of each type, and what it carries of instruments
        // not subscribed to is dropped. Swaps and futures only: false for any other
        // instrument, whose id neither ends in "-SWAP" nor in a delivery day.
        [[nodiscard]]
        bool subscribe_liquidations(std::string_view instrument_id);
        [[nodiscard]]
        bool unsubscribe_liquidations(std::string_view instrument_id);

        // History, given to `done` once, oldest first, on the loop's thread; not if the feed is
        // destroyed first. Each returns false, without calling `done`, for a key as above.
        //
        // The closed bars of `bar_type` matching `query`, from OKX's candles, paged through its
        // recent ones, then its older ones. Without a start or a limit, the latest page only.
        [[nodiscard]]
        bool request_bars(std::string_view bar_type, HistoryQuery query, HistoryDone<Bar> done);
        // OKX keeps only the latest trades for this, 500 of each instrument: those of
        // `instrument_id` matching `query`.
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

        // A bar type OKX has candles for, kept for good, with what it is in OKX's terms.
        struct CandleBars final {
            const BarType* type;
            std::string_view inst_id; // views `type`
            std::string_view bar;
            std::string topic;
        };
        [[nodiscard]]
        std::optional<CandleBars> candle_bars(const BarType* type) const;

        [[nodiscard]]
        bool change(std::string_view instrument_id, std::string_view channel, StreamKind kind, FeedData data, bool subscribe);
        [[nodiscard]]
        bool change_book(std::string_view instrument_id, bool subscribe);
        [[nodiscard]]
        bool change_liquidations(std::string_view instrument_id, bool subscribe);
        Stream& stream(StreamKind kind);
        void on_message(Stream& stream, std::string_view frame);
        void on_book(Stream& stream, const scoof::okx::BookUpdate& update, LocalTime ts_local);
        // The instrument `inst_id` names; null if it is not loaded.
        const Instrument* loaded(std::string_view inst_id) const;

        const io::IOContext& _context;
        Instruments& _instruments;
        MarketFeedConfig _config;
        MarketFeedCallbacks _callbacks;
        MarketFeedStats _stats;

        InstrumentLoader _loader;
        std::unique_ptr<details::HistoryLoader> _history;
        adapter::details::FeedStartup<InstrumentLoadError> _startup;
        adapter::details::FeedStreams<Stream, 2> _streams; // by kind
        adapter::details::BarSubscriptions _bars;
    };
}
