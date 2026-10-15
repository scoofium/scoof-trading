#pragma once

#include <cstdint>
#include <string_view>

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

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const OrderError error) noexcept {
        switch (error) {
            case OrderError::WrongOrder:        return "wrong order";
            case OrderError::InvalidTransition: return "invalid transition";
            case OrderError::InvalidUpdate:     return "invalid update";
            case OrderError::InvalidFill:       return "invalid fill";
            case OrderError::DuplicateFill:     return "duplicate fill";
            case OrderError::Overfill:          return "overfill";
            case OrderError::Overflow:          return "overflow";
        }
        return "?";
    }
}
