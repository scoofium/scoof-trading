#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace scoof {
    // Which price of the updates a bar follows: from quotes, the bid, the ask or their mid;
    // from trades, the last traded price.
    enum class PriceType: std::uint8_t {
        Bid,
        Ask,
        Mid,
        Last,
    };

    namespace details {
        inline constexpr std::array<std::string_view, 4> PRICE_TYPE_NAMES{"BID", "ASK", "MID", "LAST"};
    }

    [[nodiscard]]
    constexpr std::string_view to_string(const PriceType price_type) noexcept {
        return details::PRICE_TYPE_NAMES[static_cast<std::size_t>(price_type)];
    }
}
