#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::live::bybit {
    // Why an answer to a query of the account is nothing to go by.
    enum class QueryErrc: std::uint8_t {
        unreadable, // not the answer asked for: an error page, say
        rejected,   // Bybit answered with an error code
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const QueryErrc errc) noexcept {
        switch (errc) {
            case QueryErrc::unreadable: return "unreadable";
            case QueryErrc::rejected:   return "rejected";
        }
        return "?";
    }
}
