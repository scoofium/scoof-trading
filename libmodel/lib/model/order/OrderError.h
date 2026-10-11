#pragma once

#include <cstdint>

namespace scoof {
    // Why an Order refused an event; it is left as it was.
    enum class OrderError: std::uint8_t {
        WrongOrder,        // the event is another order's: its client id, or a fill's instrument, side or venue id
        InvalidTransition, // the event cannot happen to an order of its status, or type
        InvalidUpdate,     // a quantity not above what has filled, or a price the order has no use for or at another precision
        InvalidFill,       // a fill of nothing, or at other precisions than the order's
        DuplicateFill,     // a trade already applied
        Overfill,          // more than the order's quantity
        Overflow,          // the value of the fills does not fit
    };
}
