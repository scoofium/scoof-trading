#pragma once

#include <chrono>
#include <cstdint>
#include <vector>

#include "adapter/binance/protocol/msg/BookLevel.h"

namespace scoof::binance {
    // A book as of the update `last_update_id`, its best levels to the depth asked for: GET
    // /fapi/v1/depth. The changes after it come on "<symbol>@depth".
    struct BookSnapshot final {
        std::uint64_t last_update_id = 0;
        std::chrono::milliseconds event_time{};
        std::chrono::milliseconds time{}; // of the last change, by the matching engine
        std::vector<BookLevel> bids;      // best first
        std::vector<BookLevel> asks;      // best first
    };
}
