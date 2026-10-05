#pragma once

#include <cstdint>

namespace scoof::adapter::bybit {
    // What went wrong with a history request; HistoryError says more.
    enum class HistoryErrc: std::uint8_t {
        request_failed,     // no response: the connection or TLS failed, or it timed out
        http_error,         // a status other than 200, e.g. 403 where Bybit is blocked
        invalid_response,   // a body that is not what Bybit sends
        rejected,           // Bybit answered with a non-zero retCode
        unknown_instrument, // not among the instruments loaded
        cancelled,          // the feed was reset first
    };
}
