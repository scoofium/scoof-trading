#pragma once

#include <chrono>

#include "model/domain/Currency.h"
#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/order/LiquiditySide.h"
#include "model/order/OrderSide.h"

namespace scoof {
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
}
