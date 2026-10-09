#pragma once

#include <functional>

#include "common/OrderRequest.h"
#include "common/PrivateFeedCallbacks.h"

namespace scoof::adapter {
    // What a venue's execution client tells besides what it passes the engine, on the loop's
    // thread; `Balances` is the venue's own message of an account's balances.
    template<typename Balances>
    struct ExecutionClientCallbacks final {
        // As the venue's PrivateFeed's. on_order_event and on_position are told after the
        // engine, of the events the REST answers made as well.
        PrivateFeedCallbacks<Balances> feed{};
        std::function<void(const OrderRequestFailure& failure)> on_request_failed{};
    };
}
