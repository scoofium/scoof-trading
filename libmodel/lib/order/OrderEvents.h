#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <variant>

#include "domain/Currency.h"
#include "domain/Identifier.h"
#include "domain/InstrumentId.h"
#include "domain/Money.h"
#include "domain/Price.h"
#include "domain/Quantity.h"
#include "order/LiquiditySide.h"
#include "order/OrderSide.h"

// What happens to an order, in the order it happens: each event names the order by its client
// id, and an Order applies them to move through its life. ts_event is when it happened at the
// venue, ts_init when it was made here.
namespace scoof {
    // Sent to the venue.
    struct OrderSubmitted final {
        ClientOrderId client_order_id;
        std::chrono::milliseconds ts_event{};
        std::chrono::milliseconds ts_init{};
    };

    // Working on the venue, under the venue's id.
    struct OrderAccepted final {
        ClientOrderId client_order_id;
        VenueOrderId venue_order_id;
        std::chrono::milliseconds ts_event{};
        std::chrono::milliseconds ts_init{};
    };

    // Refused, by the venue or before it was sent.
    struct OrderRejected final {
        ClientOrderId client_order_id;
        std::string reason;
        std::chrono::milliseconds ts_event{};
        std::chrono::milliseconds ts_init{};
    };

    // A stop order's trigger price was reached.
    struct OrderTriggered final {
        ClientOrderId client_order_id;
        std::chrono::milliseconds ts_event{};
        std::chrono::milliseconds ts_init{};
    };

    // Amended: a new quantity, and for an order that has them, a new price or trigger price.
    struct OrderUpdated final {
        ClientOrderId client_order_id;
        Quantity<> quantity;
        std::optional<Price<>> price{};
        std::optional<Price<>> trigger_price{};
        std::chrono::milliseconds ts_event{};
        std::chrono::milliseconds ts_init{};
    };

    struct OrderCanceled final {
        ClientOrderId client_order_id;
        std::chrono::milliseconds ts_event{};
        std::chrono::milliseconds ts_init{};
    };

    // Its time in force ran out.
    struct OrderExpired final {
        ClientOrderId client_order_id;
        std::chrono::milliseconds ts_event{};
        std::chrono::milliseconds ts_init{};
    };

    // Part or all of an order traded: one trade on the venue. What a Position is kept from.
    struct OrderFilled final {
        ClientOrderId client_order_id;
        VenueOrderId venue_order_id;
        InstrumentId instrument_id;
        TradeId trade_id;
        OrderSide side;
        Quantity<> last_quantity;
        Price<> last_price;
        LiquiditySide liquidity_side = LiquiditySide::Taker;
        Money<> commission;          // what the venue charged, in commission_currency; below zero for a rebate
        Currency commission_currency;
        std::chrono::milliseconds ts_event{};
        std::chrono::milliseconds ts_init{};
    };

    using OrderEvent = std::variant<OrderSubmitted, OrderAccepted, OrderRejected, OrderTriggered, OrderUpdated, OrderCanceled, OrderExpired, OrderFilled>;
}
