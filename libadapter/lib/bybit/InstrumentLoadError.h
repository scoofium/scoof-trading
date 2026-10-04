#pragma once

#include <cstdint>
#include <string>

#include "bybit/enums/Category.h"

namespace scoof::adapter::bybit {
    enum class InstrumentLoadErrc: std::uint8_t {
        request_failed,   // no response: the connection or TLS failed, or it timed out
        http_error,       // a status other than 200, e.g. 403 where Bybit is blocked
        invalid_response, // a body that is not Bybit's instrument list
        rejected,         // Bybit answered with a non-zero retCode
    };

    // Why a load stopped, at which category.
    struct InstrumentLoadError final {
        InstrumentLoadErrc errc = InstrumentLoadErrc::request_failed;
        scoof::bybit::Category category = scoof::bybit::Category::Linear;
        std::string detail; // for logging: the error, status or retMsg
    };
}
