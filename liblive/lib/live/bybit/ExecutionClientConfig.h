#pragma once

#include <chrono>
#include <vector>

#include "adapter/bybit/feed/PrivateFeedConfig.h"
#include "adapter/bybit/protocol/msg/Wallet.h"
#include "adapter/bybit/protocol/trade/TradeRequests.h"
#include "live/execution/ExecutionClientCallbacks.h"

namespace scoof::live::bybit {
    struct ExecutionClientConfig final {
        // The private stream the orders' events come from. Its credentials, environment and
        // clock are the REST requests' as well: the client's RestSend must send to the
        // environment's REST host, see rest_host().
        adapter::bybit::PrivateFeedConfig feed{};
        // How long after it is made Bybit takes a request: a little more than it takes to arrive.
        std::chrono::milliseconds recv_window = scoof::bybit::DEFAULT_RECV_WINDOW;
        // Whether a sync cancels the open orders this client did not place: those left from a
        // run before, which the engine knows nothing of, or placed elsewhere on the account.
        // For a robot that owns the account; never on an account traded by other means too.
        bool cancel_foreign_orders = false;
        // How long after a failed sync it is tried again.
        std::chrono::milliseconds sync_retry = std::chrono::seconds(5);
        // When a submit's outcome is unknown, how long after the answer Bybit is asked about the
        // order, unless a push has told first; one not there by the last is rejected as never
        // placed. Empty: not asked.
        std::vector<std::chrono::milliseconds> look_up_delays{std::chrono::seconds(2), std::chrono::seconds(10), std::chrono::seconds(30)};
    };

    // What BybitExecutionClient tells besides what it passes the engine: balances as Bybit's wallets.
    using ExecutionClientCallbacks = live::ExecutionClientCallbacks<scoof::bybit::Wallet>;
}
