#pragma once

#include <cstdint>

namespace scoof::bybit {
    // Which way the market must move to reach a conditional order's trigger price: Bybit writes
    // it as the number, not a name.
    enum class TriggerDirection: std::uint8_t {
        Rise = 1, // triggered when the price rises to the trigger price
        Fall = 2, // when it falls to it
    };
}
