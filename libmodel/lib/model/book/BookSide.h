#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof {
    // A side of an order book: the bids, offers to buy, or the asks, offers to sell.
    enum class BookSide: std::uint8_t {
        Bid,
        Ask,
    };

    // Its name, for reports and logs.
    [[nodiscard]]
    constexpr std::string_view to_string(const BookSide side) noexcept {
        switch (side) {
            case BookSide::Bid: return "bid";
            case BookSide::Ask: return "ask";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::BookSide>: scoof::NameFormatter<scoof::BookSide> {};
