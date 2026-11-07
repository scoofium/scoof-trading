#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "adapter/common/details/BarSubscriptions.h"
#include "adapter/common/details/StringHash.h"
#include "adapter/common/feed/FeedData.h"
#include "adapter/common/feed/FeedOutage.h"
#include "adapter/common/feed/FeedSubscription.h"
#include "adapter/common/stream/StreamConnection.h"

namespace scoof::adapter::details {
    // Whether a market feed's stream is down, and what it carries, as the feed's keys: what
    // MarketFeedCallbacks::on_disconnected and on_reconnected tell.
    //
    // An outage is the time a stream that was connected is down: it starts with the first
    // disconnect after a connection, not with each failed attempt to connect again, and ends
    // with the next connection. Failing to connect at first is none, as nothing was received
    // to be missed; nor is a stop(), the owner's own doing, which a StreamConnection does not
    // report as a disconnect.
    class StreamOutage final {
    public:
        explicit StreamOutage(const std::string_view stream):
            _stream(stream) {}

        // `topic`, subscribed to on the stream, carries `data` of `key`; of bars, the bar types
        // BarSubscriptions keeps for the topic, so `key` is not used. A topic may carry the data
        // of several keys, each tracked so, as OKX's of every instrument of a type does. Kept
        // until the stream next goes down without the topic among its subscriptions.
        void track(std::string_view topic, FeedData data, std::string_view key);

        // `topic` no longer carries what it did of `key`, though it stays subscribed to for
        // other keys.
        void untrack(std::string_view topic, std::string_view key);

        // The stream connected: ends an outage, telling `on_reconnected`.
        void connected(std::chrono::milliseconds now, const std::function<void(const FeedOutage&)>& on_reconnected);

        // The stream's connection ended, or could not be made: starts an outage of what
        // `connection` is still subscribed to, telling `on_disconnected`, unless one has already
        // started or the stream was never connected.
        void disconnected(std::chrono::milliseconds now, const StreamConnection& connection, const BarSubscriptions& bars,
                          const std::function<void(const FeedOutage&)>& on_disconnected);

    private:
        std::string _stream;
        StringMap<std::vector<FeedSubscription>> _topics; // what each topic carries; of bars, no key
        bool _connected = false;
        std::optional<std::chrono::milliseconds> _since; // the outage's start, while one lasts
        std::vector<FeedSubscription> _lost;              // what it took down
    };
}
