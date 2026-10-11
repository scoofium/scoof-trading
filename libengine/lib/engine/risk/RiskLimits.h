#pragma once

#include <cstddef>
#include <optional>

#include "model/domain/Money.h"
#include "model/domain/Quantity.h"

namespace scoof {
    // The limits on one instrument's orders and position; those not given do not apply. Money
    // is in the instrument's quote currency, price times quantity, which is what spot and linear
    // contracts are worth; it is not for inverse contracts.
    struct RiskLimits final {
        std::optional<Quantity<>> max_order_quantity{};
        std::optional<Money<>> max_order_notional{};
        // What the position could come to on the order's side, if the order and the instrument's
        // other open orders on that side all filled.
        std::optional<Quantity<>> max_position_quantity{};
        std::optional<Money<>> max_position_notional{};
        std::optional<std::size_t> max_open_orders{};
    };
}
