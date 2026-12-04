#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <utility>

#include "adapter/common/Clock.h"
#include "adapter/common/details/BarSubscriptions.h"
#include "adapter/common/details/FeedStartup.h"
#include "adapter/common/details/FeedStreams.h"
#include "adapter/common/details/MarketStream.h"
#include "adapter/common/feed/FeedData.h"
#include "adapter/common/feed/MarketFeedCallbacks.h"
#include "adapter/common/feed/MarketFeedStats.h"
#include "adapter/common/stream/BackoffOptions.h"
#include "connect/io/IOContext.h"
#include "model/bar/BarType.h"

namespace scoof::adapter::details {
    // What every venue's MarketFeed is built of, and does alike: loading the instrument lists
    // before its streams connect, the streams by slot, the bar types subscribed to, the history
    // loader, the counts and the callbacks; and starting, stopping and resetting all of it. The
    // venue's feed adds what is its own: its subscriptions, and what its streams push.
    //
    // `LoadError` is the venue's InstrumentLoadError; `Stream` its stream, a MarketStream; `N`
    // the slots of its streams; `History` its history loader, with ready() and cancel(). `Stream`
    // and `History` may be incomplete where the feed's header declares it, so long as they are
    // complete where it uses them: the feed's constructor and destructor, and its start(), stop()
    // and reset(), which call start_feed(), stop_feed() and reset_feed() from its source.
    //
    // Of one thread, the loop's, or any while no thread runs the loop.
    template<typename LoadError, typename Stream, std::size_t N, typename History>
    class MarketFeedBase {
    public:
        using Callbacks = MarketFeedCallbacks<LoadError>;

        MarketFeedBase(const MarketFeedBase&) = delete;
        MarketFeedBase& operator=(const MarketFeedBase&) = delete;

        // The instrument lists are loaded and the streams may connect.
        [[nodiscard]]
        bool ready() const noexcept {
            return _startup.ready();
        }

        [[nodiscard]]
        const MarketFeedStats& stats() const noexcept {
            return _stats;
        }

    protected:
        // Starts a load of the venue's instrument lists, which calls `done` once.
        using Load = std::function<void(typename FeedStartup<LoadError>::Done done)>;

        // Loads through `load`, again after a failure as `retry` says, from `seed`, before
        // `history` is ready.
        MarketFeedBase(const io::IOContext& context, Callbacks callbacks, const BackoffOptions retry, const std::uint64_t seed, std::unique_ptr<History> history,
                       Load load):
            _context(context),
            _callbacks(std::move(callbacks)),
            _history(std::move(history)),
            _startup(context, retry, seed, {
                .load = std::move(load),
                .on_error = [this](const LoadError& error) {
                    if (_callbacks.on_instrument_error) {
                        _callbacks.on_instrument_error(error);
                    }
                },
                .on_ready = [this] { _history->ready(); },
                .connect = [this] { _streams.start(); },
            }) {}

        ~MarketFeedBase() = default;

        // Loads the instrument lists, trying again until a load succeeds, then connects the
        // streams subscribed to; subscriptions and history requests made before then wait. The
        // streams reconnect, and subscribe again, by themselves.
        void start_feed() {
            _startup.start();
        }

        // Closes the streams, keeping the subscriptions for the next start.
        void stop_feed() {
            _startup.stop();
            _streams.stop();
        }

        // Stops, forgets the subscriptions, and ends the history requests with HistoryErrc::cancelled.
        void reset_feed() {
            stop_feed();
            _history->cancel();
            _streams.clear();
            _bars.clear();
        }

        // The stream in `slot`, made by `make()` if it is not yet, and connected at once if the
        // feed is started and ready.
        template<typename Make>
        Stream& stream_in(const std::size_t slot, Make&& make) {
            return _streams.get(slot, _startup.live(), std::forward<Make>(make));
        }

        // The stream in `slot`; null if it was never made, so has nothing to unsubscribe from,
        // and making it would connect it.
        [[nodiscard]]
        Stream* find_stream(const std::size_t slot) const noexcept {
            return _streams.find(slot);
        }

        // What the feed's streams tell of themselves to, timing outages by `clock`, which the
        // feed holds.
        [[nodiscard]]
        MarketStreamOwner stream_owner(const Clock& clock) noexcept {
            return MarketStreamOwner{.clock = clock, .stats = _stats, .bars = _bars, .on_disconnected = _callbacks.on_disconnected,
                                     .on_reconnected = _callbacks.on_reconnected, .on_refused = _callbacks.on_refused};
        }

        // Subscribes `target` to `topic`, the venue's klines or candles, for bars of `type`,
        // written `key`.
        void subscribe_bars(Stream& target, const std::string_view topic, const BarType& type, const std::string_view key) {
            _bars.subscribe(topic, type);
            target.connection.subscribe(topic);
            target.outage.track(topic, FeedData::Bars, key);
        }

        // Unsubscribes the stream in `slot` from `topic` for bars of `type`; false, changing
        // nothing, if they are not subscribed to on it.
        [[nodiscard]]
        bool unsubscribe_bars(const std::size_t slot, const std::string_view topic, const BarType& type) {
            if (!_bars.unsubscribe(topic, type)) {
                return false;
            }
            // Subscribed, so its stream was made.
            _streams.find(slot)->connection.unsubscribe(topic);
            return true;
        }

        const io::IOContext& _context;
        Callbacks _callbacks;
        MarketFeedStats _stats;
        BarSubscriptions _bars;
        std::unique_ptr<History> _history;
        FeedStartup<LoadError> _startup; // after what its hooks use
        FeedStreams<Stream, N> _streams;
    };
}
