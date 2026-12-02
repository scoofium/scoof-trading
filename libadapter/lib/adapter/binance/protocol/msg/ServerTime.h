#pragma once

#include <chrono>

namespace scoof::binance {
    // GET /fapi/v1/time.
    struct ServerTime final {
        std::chrono::milliseconds server_time{};
    };
}
