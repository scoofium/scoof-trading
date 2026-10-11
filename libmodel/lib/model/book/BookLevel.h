#pragma once

#include "model/domain/Price.h"
#include "model/domain/Quantity.h"

namespace scoof {
    // A price level of an order book: the size resting at a price, all orders together.
    struct BookLevel final {
        Price<> price;
        Quantity<> size;

        friend constexpr bool operator==(const BookLevel&, const BookLevel&) noexcept = default;
    };
}
