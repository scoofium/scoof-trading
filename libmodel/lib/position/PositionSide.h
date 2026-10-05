#pragma once

#include <cstdint>

namespace scoof {
    // Which way a position is open.
    enum class PositionSide: std::uint8_t {
        Flat,
        Long,
        Short,
    };
}
