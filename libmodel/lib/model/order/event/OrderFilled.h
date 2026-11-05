#pragma once

#include <array>
#include <chrono>
#include <string_view>
#include <tuple>

#include "model/domain/Currency.h"
#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "model/order/LiquiditySide.h"
#include "model/order/OrderSide.h"
#include "model/schema/EnumField.h"
#include "model/schema/Field.h"
#include "model/schema/Schema.h"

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
        VenueTime ts_venue{};
        LocalTime ts_local{};
    };

    // Written only: the commission's currency is shown by its symbol, without the precision a
    // Currency has, so a fill cannot be built back from what it shows.
    template<>
    struct Schema<OrderFilled> {
        static constexpr std::string_view name = "fill";

        static constexpr std::tuple fields{
            Field{"client_order_id", [](const OrderFilled& fill) { return fill.client_order_id.value(); }},
            Field{"venue_order_id", [](const OrderFilled& fill) { return fill.venue_order_id.value(); }},
            Field{"instrument", [](const OrderFilled& fill) { return fill.instrument_id; }},
            Field{"trade_id", [](const OrderFilled& fill) { return fill.trade_id.value(); }},
            EnumField{"side", [](const OrderFilled& fill) { return fill.side; }, std::array{OrderSide::Buy, OrderSide::Sell}},
            Field{"quantity", [](const OrderFilled& fill) { return fill.last_quantity; }},
            Field{"price", [](const OrderFilled& fill) { return fill.last_price; }},
            EnumField{"liquidity", [](const OrderFilled& fill) { return fill.liquidity_side; }, std::array{LiquiditySide::Maker, LiquiditySide::Taker}},
            Field{"commission", [](const OrderFilled& fill) { return fill.commission; }},
            Field{"commission_currency", [](const OrderFilled& fill) { return fill.commission_currency.symbol(); }},
            Field{"ts_venue", [](const OrderFilled& fill) { return fill.ts_venue; }},
            Field{"ts_local", [](const OrderFilled& fill) { return fill.ts_local; }},
        };
    };
}
