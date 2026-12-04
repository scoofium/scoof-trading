#pragma once

#include <functional>
#include <string_view>

#include "adapter/common/Clock.h"
#include "adapter/common/details/BarSubscriptions.h"
#include "adapter/common/details/StreamOutage.h"
#include "adapter/common/feed/FeedOutage.h"
#include "adapter/common/feed/MarketFeedStats.h"
#include "adapter/common/stream/StreamConnection.h"
#include "adapter/common/stream/StreamOptions.h"
#include "adapter/common/stream/StreamProtocol.h"
#include "connect/io/IOContext.h"
#include "connect/ws/WSEndpoint.h"

namespace scoof::adapter::details {
    // What a market feed's streams tell of themselves, held of the feed, which outlives them:
    // the clock outages are timed by, the counts, the bar subscriptions an outage takes down, and
    // the callbacks of outages and of topics the venue has not.
    struct MarketStreamOwner final {
        const Clock& clock;
        MarketFeedStats& stats;
        const BarSubscriptions& bars;
        const std::function<void(const FeedOutage&)>& on_disconnected;
        const std::function<void(const FeedOutage&)>& on_reconnected;
        const std::function<void(std::string_view topic)>& on_refused;
    };

    // One stream of a market feed: its connection, and the outages it tells of, counting its
    // disconnects and the topics the venue refuses. A venue's feed derives its streams from it,
    // with what they keep of their data.
    //
    // Of one thread, its feed's: the loop's.
    class MarketStream {
    public:
        // What is the venue's own of a stream.
        struct Hooks final {
            // A new connection: what the stream keeps of the old one's pushes is stale, as the
            // first pushes of the new one are snapshots, and what the old one passed on may have
            // changed since. Called before the outage it ends is told of.
            std::function<void()> on_connected{};
            // A frame received.
            std::function<void(std::string_view frame)> on_message{};
        };

        // The stream named `name` in outages, of `endpoint`, which connects once started.
        MarketStream(const io::IOContext& context, std::string_view name, ws::WSEndpoint endpoint, StreamProtocol protocol, StreamOptions options,
                     MarketStreamOwner owner, Hooks hooks);

        MarketStream(const MarketStream&) = delete;
        MarketStream& operator=(const MarketStream&) = delete;

        StreamOutage outage; // before the connection, whose callbacks use it
        StreamConnection connection;

    protected:
        ~MarketStream() = default;
    };
}
