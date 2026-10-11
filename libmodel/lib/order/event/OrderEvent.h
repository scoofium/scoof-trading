#pragma once

#include <variant>

#include "domain/Identifier.h"

#include "order/event/OrderAccepted.h"
#include "order/event/OrderCanceled.h"
#include "order/event/OrderExpired.h"
#include "order/event/OrderFilled.h"
#include "order/event/OrderRejected.h"
#include "order/event/OrderSubmitted.h"
#include "order/event/OrderTriggered.h"
#include "order/event/OrderUpdated.h"

// What happens to an order, in the order it happens: each event names the order by its client
// id, and an Order applies them to move through its life. ts_event is when it happened at the
// venue, ts_init when it was made here.
namespace scoof {
    using OrderEvent = std::variant<OrderSubmitted, OrderAccepted, OrderRejected, OrderTriggered, OrderUpdated, OrderCanceled, OrderExpired, OrderFilled>;

    // The client id of the order `event` is of.
    [[nodiscard]]
    constexpr const ClientOrderId& client_order_id_of(const OrderEvent& event) noexcept {
        return std::visit([](const auto& concrete) -> const ClientOrderId& { return concrete.client_order_id; }, event);
    }
}
