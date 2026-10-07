#pragma once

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
}
