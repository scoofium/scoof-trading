#pragma once

#include <cstdint>

namespace scoof::live::bybit {
    // Why an answer to a query of the account is nothing to go by.
    enum class QueryErrc: std::uint8_t {
        unreadable, // not the answer asked for: an error page, say
        rejected,   // Bybit answered with an error code
    };
}
