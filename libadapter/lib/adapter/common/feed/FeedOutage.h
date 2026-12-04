#pragma once

#include <chrono>
#include <optional>
#include <span>
#include <string_view>

#include "adapter/common/feed/FeedSubscription.h"

namespace scoof::adapter {
    // A stream of a market feed that lost its connection, and what was lost with it: whatever
    // the venue pushed for its subscriptions from `since` until `until` never arrives, as the
    // venue does not send it again. Order books start over from a snapshot once it is back;
    // trades, quotes and the rest are simply missing.
    //
    // `since` is when the feed found the connection gone, by the feed's clock: a link that
    // went quiet before it was found broken lost data a little earlier. The views are valid
    // only during the call.
    struct FeedOutage final {
        // The venue's name for the stream: Bybit's by category ("linear"), OKX's by kind
        // ("public", "business"), Binance's by route ("public", "market").
        std::string_view stream;
        std::chrono::milliseconds since;
        // When the stream was connected again, its subscriptions sent; none while it is down.
        std::optional<std::chrono::milliseconds> until;
        // What the stream was subscribed to as it went down, in order.
        std::span<const FeedSubscription> subscriptions;
    };
}
