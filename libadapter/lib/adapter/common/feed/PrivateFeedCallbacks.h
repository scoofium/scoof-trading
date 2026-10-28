#pragma once

#include <chrono>
#include <functional>
#include <span>
#include <string_view>

#include "connect/ws/error/WSCloseInfo.h"
#include "model/account/AccountBalance.h"
#include "model/funding/FundingPayment.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/PositionSnapshot.h"

namespace scoof::adapter {
    // What a venue's PrivateFeed hands on, on the loop's thread; `Balances` is the venue's own
    // message of an account's balances.
    template<typename Balances>
    struct PrivateFeedCallbacks final {
        // Logged in, on a new connection: the subscriptions are going out. Orders and positions
        // may have moved while it was down, which only the next pushes, or the REST API, tell.
        std::function<void()> on_logged_in{};
        // The venue refused the login, saying why: the feed has stopped, as trying again with
        // the same key would not help. start() tries again.
        std::function<void(std::string_view reason)> on_login_failed{};
        // What the venue's pushes moved an order through, in order, as the venue's tracker made
        // them of the orders it tracks: for the engine's ExecutionClient::handle_event().
        std::function<void(const OrderEvent& event)> on_order_event{};
        // The venue's view of a position, as its tracker took it.
        std::function<void(const PositionSnapshot& snapshot)> on_position{};
        // Funding the venue charged or paid a position, as its tracker applied it: for the
        // engine's ExecutionClient::handle_funding(). Only of a venue that pushes it.
        std::function<void(const FundingPayment& payment)> on_funding{};
        // The account's balances, as the venue sends them.
        std::function<void(const Balances& balances)> on_balances{};
        // The same, as the model's, of the currencies the instruments loaded have: for the
        // engine's ExecutionClient::handle_balances().
        std::function<void(std::span<const AccountBalance> balances)> on_account_balances{};
        // The connection ended, or could not be made; the next attempt follows after `retry_in`.
        std::function<void(const ws::WSCloseInfo& info, std::chrono::milliseconds retry_in)> on_disconnected{};
        // The venue has no `topic`; it is subscribed to no more.
        std::function<void(std::string_view topic)> on_refused{};
    };
}
