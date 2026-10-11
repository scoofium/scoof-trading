#pragma once

#include "domain/Identifier.h"
#include "domain/Price.h"
#include "domain/Quantity.h"
#include "order/LiquiditySide.h"

namespace scoof::sim {
    // Part or all of an order traded.
    struct MatchFill final {
        ClientOrderId id;
        Quantity<> quantity;
        Price<> price;
        LiquiditySide liquidity = LiquiditySide::Taker;
    };
}
