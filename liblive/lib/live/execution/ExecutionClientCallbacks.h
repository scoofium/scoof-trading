#pragma once

#include <functional>
#include <string_view>

#include "adapter/common/feed/PrivateFeedCallbacks.h"
#include "live/execution/AccountSync.h"
#include "live/execution/OrderRequest.h"
#include "live/execution/OrderRequestFailure.h"

namespace scoof::live {
    // What a venue's execution client tells besides what it passes the engine, on the loop's
    // thread; `Balances` is the venue's own message of an account's balances.
    template<typename Balances>
    struct ExecutionClientCallbacks final {
        // As the venue's PrivateFeed's. on_order_event, on_position and on_funding are told
        // after the engine, of the events the REST answers made as well.
        adapter::PrivateFeedCallbacks<Balances> feed{};
        std::function<void(const OrderRequestFailure& failure)> on_request_failed{};
        // The account synced with the venue's REST API, after a login: the client is ready.
        // Only of a venue whose client syncs.
        std::function<void(const AccountSync& sync)> on_synced{};
        // A sync failed, saying why; it is tried again.
        std::function<void(std::string_view reason)> on_sync_failed{};
    };
}
