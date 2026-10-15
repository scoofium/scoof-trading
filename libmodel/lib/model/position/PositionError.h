#pragma once

#include <cstdint>
#include <string_view>

namespace scoof {
    // Why a Position refused a fill; it is left as it was.
    enum class PositionError: std::uint8_t {
        WrongInstrument, // the fill is of another instrument
        InvalidFill,     // a fill of nothing, or at other precisions than the position's
        Overflow,        // the position, its cost or its profit does not fit
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const PositionError error) noexcept {
        switch (error) {
            case PositionError::WrongInstrument: return "wrong instrument";
            case PositionError::InvalidFill:     return "invalid fill";
            case PositionError::Overflow:        return "overflow";
        }
        return "?";
    }
}
