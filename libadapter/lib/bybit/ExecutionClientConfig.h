#pragma once

#include <chrono>

#include "bybit/PrivateFeedConfig.h"
#include "bybit/TradeRequests.h"
#include "bybit/msg/Wallet.h"
#include "common/ExecutionClientCallbacks.h"

namespace scoof::adapter::bybit {
    struct ExecutionClientConfig final {
        // The private stream the orders' events come from. Its credentials and clock are the REST
        // requests' as well; a testnet key trades on the testnet only, whose REST host the
        // client's RestSend must send to.
        PrivateFeedConfig feed{};
        // How long after it is made Bybit takes a request: a little more than it takes to arrive.
        std::chrono::milliseconds recv_window = scoof::bybit::DEFAULT_RECV_WINDOW;
    };

    // What BybitExecutionClient tells besides what it passes the engine: balances as Bybit's wallets.
    using ExecutionClientCallbacks = adapter::ExecutionClientCallbacks<scoof::bybit::Wallet>;
}
