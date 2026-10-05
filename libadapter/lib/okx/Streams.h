#pragma once

#include <string>
#include <string_view>

#include "common/StreamProtocol.h"
#include "ws/WSEndpoint.h"

namespace scoof::adapter::okx {
    // Where OKX's public stream is, which MarketFeed takes best bids and asks from; the demo
    // (paper trading) one when `demo`.
    [[nodiscard]]
    ws::WSEndpoint public_stream_endpoint(bool demo = false);

    // Where OKX's business stream is, which MarketFeed takes trades and candles from.
    [[nodiscard]]
    ws::WSEndpoint business_stream_endpoint(bool demo = false);

    // A StreamConnection's topic for `channel` of `inst_id`, "<channel>:<inst_id>", which
    // stream_protocol() turns back into OKX's arguments.
    [[nodiscard]]
    std::string topic(std::string_view channel, std::string_view inst_id);

    // How OKX's streams take requests: subscribe and unsubscribe of up to 50 channels a frame,
    // well under OKX's 64 KB, and a "ping" every 20 seconds, as OKX drops a connection quiet
    // for 30.
    [[nodiscard]]
    StreamProtocol stream_protocol();
}
