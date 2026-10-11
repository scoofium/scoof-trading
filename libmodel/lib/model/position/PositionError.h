#pragma once

#include <cstdint>

namespace scoof {
    // Why a Position refused a fill; it is left as it was.
    enum class PositionError: std::uint8_t {
        WrongInstrument, // the fill is of another instrument
        InvalidFill,     // a fill of nothing, or at other precisions than the position's
        Overflow,        // the position, its cost or its profit does not fit
    };
}
