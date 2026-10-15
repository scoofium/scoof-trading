#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::adapter {
    // What went wrong with a history request; HistoryError says more.
    enum class HistoryErrc: std::uint8_t {
        request_failed,     // no response: the connection or TLS failed, or it timed out
        http_error,         // a status other than 200, e.g. 403 where the venue is blocked
        invalid_response,   // a body that is not what the venue sends
        rejected,           // the venue answered with an error code
        unknown_instrument, // not among the instruments loaded
        cancelled,          // the feed was reset first
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const HistoryErrc errc) noexcept {
        switch (errc) {
            case HistoryErrc::request_failed:     return "request failed";
            case HistoryErrc::http_error:         return "HTTP error";
            case HistoryErrc::invalid_response:   return "invalid response";
            case HistoryErrc::rejected:           return "rejected";
            case HistoryErrc::unknown_instrument: return "unknown instrument";
            case HistoryErrc::cancelled:          return "cancelled";
        }
        return "?";
    }
}
