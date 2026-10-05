#pragma once

#include <cstdint>

namespace scoof {
    // How long an order stays on the venue.
    enum class TimeInForce: std::uint8_t {
        GoodTillCancel,    // until filled or canceled
        ImmediateOrCancel, // what fills at once; the rest is canceled
        FillOrKill,        // all of it at once, or none
    };
}
