#pragma once

#include <chrono>
#include <vector>

#include "adapter/binance/feed/PrivateFeedConfig.h"
#include "adapter/binance/protocol/msg/AccountUpdate.h"
#include "adapter/binance/protocol/trade/TradeRequests.h"
#include "live/execution/ExecutionClientCallbacks.h"

namespace scoof::live::binance {
    struct ExecutionClientConfig final {
        // The user data stream the orders' events come from. Its credentials, environment and
        // clock are the REST requests' as well: the client's RestSend must send to the
        // environment's REST host, see rest_host().
        adapter::binance::PrivateFeedConfig feed{};
        // How long after it is made Binance takes a request: a little more than it takes to arrive.
        std::chrono::milliseconds recv_window = scoof::binance::DEFAULT_RECV_WINDOW;
        // Whether a sync cancels the open orders this client did not place: those left from a
        // run before, which the engine knows nothing of, or placed elsewhere on the account.
        // For a robot that owns the account; never on an account traded by other means too.
        bool cancel_foreign_orders = false;
        // How long after a failed sync it is tried again.
        std::chrono::milliseconds sync_retry = std::chrono::seconds(5);
        // How often the account's funding is asked for, as the stream tells it only as a change
        // of the balance: funding is charged every few hours, so the positions have it within
        // this of being charged. Zero asks for none.
        std::chrono::milliseconds funding_poll{std::chrono::minutes(5)};
        // When a submit's outcome is unknown, how long after the answer Binance is asked about
        // the order, unless a push has told first; one not there by the last is rejected as never
        // placed. Empty: not asked.
        std::vector<std::chrono::milliseconds> look_up_delays{std::chrono::seconds(2), std::chrono::seconds(10), std::chrono::seconds(30)};
    };

    // What BinanceExecutionClient tells besides what it passes the engine: balances as
    // Binance's ACCOUNT_UPDATE has them.
    using ExecutionClientCallbacks = live::ExecutionClientCallbacks<scoof::binance::AccountUpdate>;
}
