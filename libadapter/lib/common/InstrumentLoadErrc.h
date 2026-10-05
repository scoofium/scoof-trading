#pragma once

#include <cstdint>

namespace scoof::adapter {
    // Why a load of a venue's instrument lists stopped.
    enum class InstrumentLoadErrc: std::uint8_t {
        request_failed,   // no response: the connection or TLS failed, or it timed out
        http_error,       // a status other than 200, e.g. 403 where the venue is blocked
        invalid_response, // a body that is not the venue's instrument list
        rejected,         // the venue answered with an error code
    };
}
