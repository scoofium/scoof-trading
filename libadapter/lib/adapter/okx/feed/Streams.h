#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "adapter/common/stream/StreamProtocol.h"
#include "connect/ws/WSEndpoint.h"

namespace scoof::adapter::okx {
    // Where OKX's public stream is, which MarketFeed takes best bids and asks from; the demo
    // (paper trading) one when `demo`.
    [[nodiscard]]
    ws::WSEndpoint public_stream_endpoint(bool demo = false);

    // Where OKX's business stream is, which MarketFeed takes trades and candles from.
    [[nodiscard]]
    ws::WSEndpoint business_stream_endpoint(bool demo = false);

    // A StreamConnection's topic for `channel` of `inst_id`, "<channel>:<inst_id>", which
    // stream_protocol() turns back into OKX's arguments. Of a channel OKX serves for all the
    // instruments of a type, such as "liquidation-orders", `inst_id` is the type: "SWAP".
    [[nodiscard]]
    std::string topic(std::string_view channel, std::string_view inst_id);

    // How OKX's streams take requests: subscribe and unsubscribe of up to 50 channels a frame,
    // well under OKX's 64 KB, and a "ping" every 20 seconds, as OKX drops a connection quiet
    // for 30.
    [[nodiscard]]
    StreamProtocol stream_protocol();

    // Where OKX's private stream is, of the account's orders, positions and balances.
    [[nodiscard]]
    ws::WSEndpoint private_stream_endpoint(bool demo = false);

    // A StreamConnection's topic for the private `channel` of instruments of `inst_type`,
    // "<channel>:<inst_type>", or "<channel>" for one of no type, such as "account", which
    // private_stream_protocol() turns back into OKX's arguments.
    [[nodiscard]]
    std::string private_topic(std::string_view channel, std::string_view inst_type = {});

    // How OKX's private stream takes requests: as stream_protocol(), of private topics, after
    // `login`, OKX's login request, made anew for each connection, as it is of its time.
    [[nodiscard]]
    StreamProtocol private_stream_protocol(std::function<std::string()> login);
}
