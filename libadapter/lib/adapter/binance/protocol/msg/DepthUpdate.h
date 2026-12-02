#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "adapter/binance/protocol/msg/BookLevel.h"

namespace scoof::binance {
    // A change of a book: a push of "<symbol>@depth@100ms" (or of 250 or 500 ms), the levels
    // whose size changed within it, numbered by the updates it holds. It follows the change
    // whose final update id is its `previous_final_update_id`; a book starts from GET
    // /fapi/v1/depth.
    struct DepthUpdate final {
        std::chrono::milliseconds event_time{};
        std::chrono::milliseconds time{}; // of the last change, by the matching engine
        std::string symbol;
        std::uint64_t first_update_id = 0;                       // U
        std::uint64_t final_update_id = 0;                       // u
        std::optional<std::uint64_t> previous_final_update_id{}; // pu
        std::vector<BookLevel> bids;
        std::vector<BookLevel> asks;
    };
}
