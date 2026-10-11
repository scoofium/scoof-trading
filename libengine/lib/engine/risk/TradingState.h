#pragma once

#include <cstdint>

namespace scoof {
    // How far the risk engine lets trading go, from the least strict to the most: each state
    // denies what the one before it allows, and more.
    enum class TradingState: std::uint8_t {
        Active,   // orders within the limits pass
        Reducing, // only orders that reduce a position pass
        Halted,   // no order passes; cancels still do
    };
}
