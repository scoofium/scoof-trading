#pragma once

#include <chrono>

#include "domain/Currency.h"
#include "domain/Identifier.h"
#include "domain/InstrumentId.h"
#include "domain/Money.h"
#include "domain/Price.h"
#include "domain/Quantity.h"
#include "order/LiquiditySide.h"
#include "order/OrderSide.h"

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
