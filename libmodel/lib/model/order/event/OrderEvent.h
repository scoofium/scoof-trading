#pragma once

#include <variant>

#include "model/domain/Identifier.h"

#include "model/order/event/OrderAccepted.h"
#include "model/order/event/OrderCanceled.h"
#include "model/order/event/OrderExpired.h"
#include "model/order/event/OrderFilled.h"
#include "model/order/event/OrderRejected.h"
#include "model/order/event/OrderSubmitted.h"
#include "model/order/event/OrderTriggered.h"
#include "model/order/event/OrderUpdated.h"

// What happens to an order, in the order it happens: each event names the order by its client
// id, and an Order applies them to move through its life. ts_venue is when it happened by the
// venue's clock, and only ever that: some events may have none, as they say. ts_local is when it
// was made here, which every event has.
namespace scoof {
    using OrderEvent = std::variant<OrderSubmitted, OrderAccepted, OrderRejected, OrderTriggered, OrderUpdated, OrderCanceled, OrderExpired, OrderFilled>;

    // The client id of the order `event` is of.
    [[nodiscard]]
    constexpr const ClientOrderId& client_order_id_of(const OrderEvent& event) noexcept {
        return std::visit([](const auto& concrete) -> const ClientOrderId& { return concrete.client_order_id; }, event);
    }
}
