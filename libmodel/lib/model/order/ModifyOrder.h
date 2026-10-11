#pragma once

#include <optional>

#include "model/domain/Identifier.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"

namespace scoof {
    // New terms for an open order, those given: its quantity, its limit price, its trigger
    // price. The venue answers with an OrderUpdated, or keeps the order as it was.
    struct ModifyOrder final {
        ClientOrderId client_order_id;
        std::optional<Quantity<>> quantity{};
        std::optional<Price<>> price{};
        std::optional<Price<>> trigger_price{};
    };
}
