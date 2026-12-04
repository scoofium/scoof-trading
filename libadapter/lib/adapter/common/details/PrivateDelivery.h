#pragma once

#include <optional>
#include <vector>

#include "adapter/common/feed/PrivateFeedCallbacks.h"
#include "adapter/common/feed/PrivateFeedStats.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/PositionSnapshot.h"

namespace scoof::adapter::details {
    // What a venue's PrivateFeed hands on of what its tracker made of a push, as every venue's
    // does: to its `callbacks`, those set, counted in `stats`. `Balances` is the venue's own
    // message of an account's balances.

    // The events an order or a fill moved its order through, in order.
    template<typename Balances>
    void deliver_events(const std::vector<OrderEvent>& events, const PrivateFeedCallbacks<Balances>& callbacks, PrivateFeedStats& stats) {
        for (const OrderEvent& event: events) {
            ++stats.order_events;
            if (callbacks.on_order_event) {
                callbacks.on_order_event(event);
            }
        }
    }

    // The venue's view of a position, if the tracker took it.
    template<typename Balances>
    void deliver_position(const std::optional<PositionSnapshot>& snapshot, const PrivateFeedCallbacks<Balances>& callbacks, PrivateFeedStats& stats) {
        if (!snapshot) {
            return;
        }
        ++stats.positions;
        if (callbacks.on_position) {
            callbacks.on_position(*snapshot);
        }
    }

    // The account's `balances`, as the venue sent them, and as the model's, which `convert()`
    // makes of them only when they are asked for.
    template<typename Balances, typename Convert>
    void deliver_balances(const Balances& balances, Convert&& convert, const PrivateFeedCallbacks<Balances>& callbacks, PrivateFeedStats& stats) {
        ++stats.balances;
        if (callbacks.on_account_balances) {
            callbacks.on_account_balances(convert());
        }
        if (callbacks.on_balances) {
            callbacks.on_balances(balances);
        }
    }
}
