#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // The best bid and ask of a book, each time either changes: a push of "<symbol>@bookTicker".
    struct BookTicker final {
        std::uint64_t update_id = 0; // of the book
        std::chrono::milliseconds event_time{};
        std::chrono::milliseconds time{}; // of the change, by the matching engine
        std::string symbol;
        protocol::Decimal bid_price{0, 0};
        protocol::Decimal bid_size{0, 0};
        protocol::Decimal ask_price{0, 0};
        protocol::Decimal ask_size{0, 0};
    };
}
