#pragma once

#include <functional>
#include <string>

#include "adapter/bybit/Environment.h"
#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/common/stream/StreamProtocol.h"
#include "connect/ws/WSEndpoint.h"

namespace scoof::adapter::bybit {
    // Where `environment`'s public stream of `category` is: mainnet's for demo trading, whose
    // market data it is.
    [[nodiscard]]
    ws::WSEndpoint public_stream_endpoint(scoof::bybit::Category category, Environment environment = Environment::mainnet);

    // How Bybit's public streams take requests: subscribe and unsubscribe of at most 10 topics a
    // frame, the most spot takes, and a ping every 20 seconds, as Bybit advises.
    [[nodiscard]]
    StreamProtocol public_stream_protocol();

    // Where `environment`'s private stream is, of every category.
    [[nodiscard]]
    ws::WSEndpoint private_stream_endpoint(Environment environment = Environment::mainnet);

    // How Bybit's private stream takes requests: as the public ones, after `login`, Bybit's auth
    // request, made anew for each connection, as it expires.
    [[nodiscard]]
    StreamProtocol private_stream_protocol(std::function<std::string()> login);
}
