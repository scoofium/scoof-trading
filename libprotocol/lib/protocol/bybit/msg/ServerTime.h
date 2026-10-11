#pragma once

#include <chrono>

namespace scoof::bybit {
    // Bybit's clock, from GET /v5/market/time: what auth expiries and request timestamps are
    // checked against.
    struct ServerTime final {
        std::chrono::seconds seconds{};
        std::chrono::nanoseconds nanoseconds{}; // the same moment, more precisely
    };
}
