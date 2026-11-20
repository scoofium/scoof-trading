#pragma once

#include <chrono>
#include <functional>
#include <vector>

#include "adapter/bybit/Environment.h"
#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/common/Clock.h"
#include "adapter/common/stream/BackoffOptions.h"
#include "adapter/common/stream/StreamOptions.h"
#include "connect/ws/WSEndpoint.h"

namespace scoof::adapter::bybit {
    struct MarketFeedConfig final {
        // The instrument lists loaded at start, before any stream connects: what can be
        // subscribed to. Inverse contracts and options are not modelled, so their lists would
        // load nothing.
        std::vector<scoof::bybit::Category> categories{scoof::bybit::Category::Linear, scoof::bybit::Category::Spot};
        // The levels of the order books subscribe_book() keeps: 50, 200 or 1000; each deeper
        // book comes less often, every 20, 100 or 200 ms. Depth 1 is the quotes'.
        unsigned book_depth = 50;
        // Which of Bybit's systems, for the streams' default endpoints: mainnet's for demo
        // trading, whose market data it is. The RestFetch must fetch from the same, see
        // market_rest_host().
        Environment environment = Environment::mainnet;
        // Where each category's public stream is; Bybit's, see public_stream_endpoint(), if empty.
        std::function<ws::WSEndpoint(scoof::bybit::Category)> endpoint{};
        // For each stream's connection.
        StreamOptions stream{};
        // The delays between attempts to load the instrument lists, when one fails.
        BackoffOptions instrument_retry{.initial = std::chrono::seconds(1), .max = std::chrono::minutes(1)};
        // The time data is stamped as received with (ts_local); the system clock if empty.
        Clock clock{};
    };
}
