#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "bybit/enums/UpdateType.h"
#include "common/DecimalText.h"

namespace scoof::bybit {
    struct OrderBookLevel final {
        protocol::Decimal price{0, 0};
        protocol::Decimal size{0, 0}; // zero in a delta: the level is gone
    };

    // A push of topic "orderbook.<depth>.<symbol>". A delta changes the book the last snapshot
    // started; an update id of 1 is a snapshot again, after a restart on Bybit's side.
    struct OrderBookUpdate final {
        std::string symbol;
        unsigned depth = 0;
        UpdateType type = UpdateType::Snapshot;
        std::chrono::milliseconds ts{};  // when the system generated the data
        std::chrono::milliseconds cts{}; // when the matching engine did; absent for spot (0)
        std::vector<OrderBookLevel> bids; // best first
        std::vector<OrderBookLevel> asks; // best first
        std::uint64_t update_id = 0;
        std::uint64_t seq = 0; // cross sequence, to line the book up with other books
    };
}
