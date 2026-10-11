#pragma once

#include <cstdint>

namespace scoof {
    // Whether a fill added liquidity to the book or took it, which venues charge differently.
    enum class LiquiditySide: std::uint8_t {
        Maker, // the order was resting in the book
        Taker, // the order traded against one resting there
    };
}
