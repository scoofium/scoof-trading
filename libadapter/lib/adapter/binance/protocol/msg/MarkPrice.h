#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // A contract's mark price and, of a perpetual, its funding: a push of
    // "<symbol>@markPrice@1s". A dated future has no funding rate, and a next funding time of 0,
    // both read as none.
    struct MarkPrice final {
        std::chrono::milliseconds event_time{};
        std::string symbol;
        protocol::Decimal mark_price{0, 0};
        std::optional<protocol::Decimal> index_price{};
        std::optional<protocol::Decimal> funding_rate{}; // charged at the next funding time
        std::optional<std::chrono::milliseconds> next_funding_time{};
    };
}
