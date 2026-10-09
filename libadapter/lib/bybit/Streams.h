#pragma once

#include <functional>
#include <string>

#include "bybit/enums/Category.h"
#include "common/StreamProtocol.h"
#include "ws/WSEndpoint.h"

namespace scoof::adapter::bybit {
    // Where Bybit's public stream of `category` is: mainnet, or testnet when `testnet`.
    [[nodiscard]]
    ws::WSEndpoint public_stream_endpoint(scoof::bybit::Category category, bool testnet = false);

    // How Bybit's public streams take requests: subscribe and unsubscribe of at most 10 topics a
    // frame, the most spot takes, and a ping every 20 seconds, as Bybit advises.
    [[nodiscard]]
    StreamProtocol public_stream_protocol();

    // Where Bybit's private stream is, of every category: mainnet, or testnet when `testnet`.
    [[nodiscard]]
    ws::WSEndpoint private_stream_endpoint(bool testnet = false);

    // How Bybit's private stream takes requests: as the public ones, after `login`, Bybit's auth
    // request, made anew for each connection, as it expires.
    [[nodiscard]]
    StreamProtocol private_stream_protocol(std::function<std::string()> login);
}
