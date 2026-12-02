#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "tools/protocol/NamedEnum.h"

namespace scoof::binance {
    using protocol::to_string;

    // The side of an order, a trade's taker, or a liquidation's order.
    enum class Side: std::uint8_t {
        Buy,
        Sell
    };

    constexpr auto enum_names(Side) noexcept {
        return std::to_array<std::string_view>({"BUY", "SELL"});
    }
}
