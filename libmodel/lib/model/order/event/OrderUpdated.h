#pragma once

#include <chrono>
#include <optional>

#include "model/domain/Identifier.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"

namespace scoof {
    // Amended: a new quantity, and for an order that has them, a new price or trigger price.
    struct OrderUpdated final {
        ClientOrderId client_order_id;
        Quantity<> quantity;
        std::optional<Price<>> price{};
        std::optional<Price<>> trigger_price{};
        std::chrono::milliseconds ts_venue{};
        std::chrono::milliseconds ts_local{};
    };
}
