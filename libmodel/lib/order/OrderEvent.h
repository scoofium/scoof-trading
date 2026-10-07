#pragma once

#include <variant>

#include "order/OrderAccepted.h"
#include "order/OrderCanceled.h"
#include "order/OrderExpired.h"
#include "order/OrderFilled.h"
#include "order/OrderRejected.h"
#include "order/OrderSubmitted.h"
#include "order/OrderTriggered.h"
#include "order/OrderUpdated.h"

// What happens to an order, in the order it happens: each event names the order by its client
// id, and an Order applies them to move through its life. ts_event is when it happened at the
// venue, ts_init when it was made here.
namespace scoof {
    using OrderEvent = std::variant<OrderSubmitted, OrderAccepted, OrderRejected, OrderTriggered, OrderUpdated, OrderCanceled, OrderExpired, OrderFilled>;
}
