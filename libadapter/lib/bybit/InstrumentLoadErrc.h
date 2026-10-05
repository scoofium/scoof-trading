#pragma once

#include <cstdint>

namespace scoof::adapter::bybit {
    // Why a load of Bybit's instrument lists stopped.
    enum class InstrumentLoadErrc: std::uint8_t {
        request_failed,   // no response: the connection or TLS failed, or it timed out
        http_error,       // a status other than 200, e.g. 403 where Bybit is blocked
        invalid_response, // a body that is not Bybit's instrument list
        rejected,         // Bybit answered with a non-zero retCode
    };
}
