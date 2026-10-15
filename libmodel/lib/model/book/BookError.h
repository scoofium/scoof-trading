#pragma once

#include <cstdint>
#include <string_view>

namespace scoof {
    // Why an OrderBook refused an update; it is left as it was.
    enum class BookError: std::uint8_t {
        WrongInstrument, // the update is of another instrument
        WrongPrecision,  // its prices or sizes are not at the book's precisions
        Stale,           // its sequence is not past the last applied
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const BookError error) noexcept {
        switch (error) {
            case BookError::WrongInstrument: return "wrong instrument";
            case BookError::WrongPrecision:  return "wrong precision";
            case BookError::Stale:           return "stale";
        }
        return "?";
    }
}
