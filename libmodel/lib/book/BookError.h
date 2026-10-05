#pragma once

#include <cstdint>

namespace scoof {
    // Why an OrderBook refused an update; it is left as it was.
    enum class BookError: std::uint8_t {
        WrongInstrument, // the update is of another instrument
        WrongPrecision,  // its prices or sizes are not at the book's precisions
        Stale,           // its sequence is not past the last applied
    };
}
