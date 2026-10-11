#pragma once

#include <cstdint>

namespace scoof {
    // Which side took liquidity in a trade: a buyer lifting an ask, or a seller hitting a bid.
    enum class AggressorSide: std::uint8_t {
        NoAggressor,
        Buyer,
        Seller,
    };
}
