#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "TradeTick.h"
#include "bar/Bar.h"
#include "bar/BarType.h"
#include "common/Backoff.h"
#include "common/HistoryOutcome.h"
#include "common/HistoryQuery.h"
#include "common/MarketFeedStats.h"
#include "common/RestFetch.h"
#include "domain/Currencies.h"
#include "instrument/Instruments.h"
#include "io/IOContext.h"
#include "io/Timer.h"
#include "okx/ContractSizes.h"
#include "okx/InstrumentLoader.h"
#include "okx/MarketFeedCallbacks.h"
#include "okx/MarketFeedConfig.h"
#include "okx/StreamKind.h"

namespace scoof::adapter::okx {
    namespace details {
        class HistoryLoader;
    }

    // OKX's public market data as the model's: quotes from each instrument's best bid and ask
    // ("bbo-tbt"), every trade ("trades-all"), and bars from closed candles, live over its
    // streams, and trades and bars of the past over its REST API. Keys are the engine's, made by
    // Symbology: instrument ids for quotes and trades, written bar types for bars. Sizes of
    // linear contracts are in the base currency, see ContractSizes.
    //
    // start() loads the instrument lists of the configured types, trying again until it
    // succeeds, then connects the streams subscribed to; subscriptions and history requests made
    // before then wait. Streams reconnect, and subscribe again, by themselves.
    //
    // Not thread-safe: use it on the loop's thread, or while no thread runs the loop.
    class MarketFeed final {
    public:
        // The registries, which the loaded lists go into, must outlive it.
        MarketFeed(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, ContractSizes& contract_sizes,
                   MarketFeedConfig config, MarketFeedCallbacks callbacks);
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
        bool subscribe_quotes(std::string_view instrument_id);
        bool unsubscribe_quotes(std::string_view instrument_id);
        bool subscribe_trades(std::string_view instrument_id);
        bool unsubscribe_trades(std::string_view instrument_id);
        bool subscribe_bars(std::string_view bar_type);
        bool unsubscribe_bars(std::string_view bar_type);

        // History, given to `done` once, oldest first, on the loop's thread; not if the feed is
        // destroyed first. Each returns false, without calling `done`, for a key as above.
        //
        // The closed bars of `bar_type` matching `query`, from OKX's candles, paged through its
        // recent ones, then its older ones. Without a start or a limit, the latest page only.
        bool request_bars(std::string_view bar_type, HistoryQuery query, HistoryDone<Bar> done);
        // OKX keeps only the latest trades for this, 500 of each instrument: those of
        // `instrument_id` matching `query`.
        bool request_trades(std::string_view instrument_id, HistoryQuery query, HistoryDone<TradeTick> done);

        // The instrument lists are loaded and the streams may connect.
        [[nodiscard]]
        bool ready() const noexcept {
            return _ready;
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
        };
        std::optional<CandleBars> candle_bars(std::string_view bar_type);

        bool change(std::string_view instrument_id, std::string_view channel, StreamKind kind, bool subscribe);
        Stream& stream(StreamKind kind);
        void load_instruments();
        void on_message(Stream& stream, std::string_view frame);
        [[nodiscard]]
        std::chrono::milliseconds now() const;

        const io::IOContext& _context;
        Instruments& _instruments;
        ContractSizes& _contract_sizes;
        MarketFeedConfig _config;
        MarketFeedCallbacks _callbacks;
        MarketFeedStats _stats;

        InstrumentLoader _loader;
        std::unique_ptr<details::HistoryLoader> _history;
        Backoff _load_backoff;
        io::Timer _load_retry;
        bool _started = false;
        bool _ready = false;

        std::array<std::unique_ptr<Stream>, 2> _streams; // by kind, made on first use

        // Each bar type subscribed to, kept for good, as the bars made of it refer to it.
        std::deque<BarType> _bar_types;
        std::unordered_map<std::string, const BarType*> _bar_type_by_key;
        // The bar types subscribed to per candle topic, with their counts.
        std::unordered_map<std::string, std::unordered_map<const BarType*, std::size_t>> _bars_by_topic;
    };
}
