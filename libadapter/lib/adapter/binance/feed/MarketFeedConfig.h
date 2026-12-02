#pragma once

#include <chrono>
#include <functional>

#include "adapter/binance/Environment.h"
#include "adapter/binance/feed/MarketRoute.h"
#include "adapter/common/Clock.h"
#include "adapter/common/stream/BackoffOptions.h"
#include "adapter/common/stream/StreamOptions.h"
#include "connect/ws/WSEndpoint.h"

namespace scoof::adapter::binance {
    struct MarketFeedConfig final {
        // The levels of each side of the snapshot subscribe_book() starts a book from, over
        // REST: 5, 10, 20, 50, 100, 500 or 1000, the deeper the heavier on the rate limit. Its
        // changes then come at every depth, so the book grows past it, its far levels as old as
        // the last change Binance sent of them.
        unsigned book_depth = 1000;
        // The delay before a snapshot is asked for again, when Binance did not give one.
        std::chrono::milliseconds snapshot_retry = std::chrono::seconds(1);
        // Which of Binance's systems, for the streams' default endpoints. The RestFetch must
        // fetch from the same, see rest_host().
        Environment environment = Environment::mainnet;
        // Where each route's stream is; Binance's, see market_stream_endpoint(), if empty.
        std::function<ws::WSEndpoint(MarketRoute)> endpoint{};
        // For each stream's connection.
        StreamOptions stream{};
        // The delays between attempts to load the instrument list, when one fails.
        BackoffOptions instrument_retry{.initial = std::chrono::seconds(1), .max = std::chrono::minutes(1)};
        // The time data is stamped as received with (ts_local); the system clock if empty.
        Clock clock{};
    };
}
