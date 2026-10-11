#pragma once

#include "model/domain/Identifier.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/order/LiquiditySide.h"

namespace scoof::sim {
    // Part or all of an order traded.
    struct MatchFill final {
        ClientOrderId id;
        Quantity<> quantity;
        Price<> price;
        LiquiditySide liquidity = LiquiditySide::Taker;
    };
}
