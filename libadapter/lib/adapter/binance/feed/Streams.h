#pragma once

#include <string_view>

#include "adapter/binance/Environment.h"
#include "adapter/binance/feed/MarketRoute.h"
#include "adapter/common/stream/StreamProtocol.h"
#include "connect/ws/WSEndpoint.h"

namespace scoof::adapter::binance {
    // Where `environment`'s market stream of `route` is.
    [[nodiscard]]
    ws::WSEndpoint market_stream_endpoint(MarketRoute route, Environment environment = Environment::mainnet);

    // How Binance's market streams take requests: SUBSCRIBE and UNSUBSCRIBE of at most 50 streams
    // a frame, so that a feed of many instruments sends few, as Binance closes a connection sent
    // more than 10 frames a second. No ping: Binance pings, and the WebSocket client answers.
    [[nodiscard]]
    StreamProtocol market_stream_protocol();

    // Where `environment`'s user data stream of `listen_key` is.
    [[nodiscard]]
    ws::WSEndpoint private_stream_endpoint(std::string_view listen_key, Environment environment = Environment::mainnet);
}
