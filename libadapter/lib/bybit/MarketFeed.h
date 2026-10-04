#pragma once

#include <array>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

#include "bar/BarType.h"
#include "bybit/InstrumentLoader.h"
#include "bybit/MarketFeedCallbacks.h"
#include "bybit/MarketFeedConfig.h"
#include "bybit/MarketFeedStats.h"
#include "common/Backoff.h"
#include "common/RestFetch.h"
#include "domain/Currencies.h"
#include "instrument/Instruments.h"
#include "io/IOContext.h"
#include "io/Timer.h"

namespace scoof::adapter::bybit {
    // Bybit's public market data as the model's: quotes from each symbol's depth-1 book, trades,
    // and bars from closed klines. Keys are the engine's, made by Symbology: instrument ids for
    // quotes and trades, written bar types for bars.
    //
    // start() loads the instrument lists of the configured categories, trying again until it
    // succeeds, then connects a stream for each category subscribed to; subscriptions made
    // before then wait. Streams reconnect, and subscribe again, by themselves.
    //
    // Not thread-safe: use it on the loop's thread, or while no thread runs the loop.
    class MarketFeed final {
    public:
        // `instruments` and `currencies`, which the loaded lists go into, must outlive it.
        MarketFeed(const io::IOContext& context, RestFetch fetch, Instruments& instruments, Currencies& currencies, MarketFeedConfig config, MarketFeedCallbacks callbacks);
        ~MarketFeed();

        MarketFeed(const MarketFeed&) = delete;
        MarketFeed& operator=(const MarketFeed&) = delete;

        void start();
        // Closes the streams, keeping the subscriptions for the next start().
        void stop();
        // Stops, and forgets the subscriptions.
        void reset();

        // Each returns false, changing nothing, for a key that is not a Bybit instrument of a
        // modelled category, or a bar type Bybit has no klines for. Subscriptions are counted:
        // as many unsubscribes as subscribes end one.
        bool subscribe_quotes(std::string_view instrument_id);
        bool unsubscribe_quotes(std::string_view instrument_id);
        bool subscribe_trades(std::string_view instrument_id);
        bool unsubscribe_trades(std::string_view instrument_id);
        bool subscribe_bars(std::string_view bar_type);
        bool unsubscribe_bars(std::string_view bar_type);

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

        // The topic of the quotes or trades of `instrument_id`, and the category it is in.
        bool change(std::string_view instrument_id, std::string_view topic_prefix, bool subscribe);
        Stream& stream(scoof::bybit::Category category);
        void load_instruments();
        void on_message(Stream& stream, std::string_view frame);
        [[nodiscard]]
        std::chrono::milliseconds now() const;

        const io::IOContext& _context;
        Instruments& _instruments;
        Currencies& _currencies;
        MarketFeedConfig _config;
        MarketFeedCallbacks _callbacks;
        MarketFeedStats _stats;

        InstrumentLoader _loader;
        Backoff _load_backoff;
        io::Timer _load_retry;
        bool _started = false;
        bool _ready = false;

        std::array<std::unique_ptr<Stream>, 4> _streams; // by category, made on first use

        // Each bar type subscribed to, kept for good, as the bars made of it refer to it.
        std::deque<BarType> _bar_types;
        std::unordered_map<std::string, const BarType*> _bar_type_by_key;
        // The bar types subscribed to per kline topic, with their counts.
        std::unordered_map<std::string, std::unordered_map<const BarType*, std::size_t>> _bars_by_topic;
    };
}
