#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "tools/protocol/NamedEnum.h"

namespace scoof::binance {
    using protocol::to_string;

    // Where an order is. EXPIRED_IN_MATCH is one self-trade prevention expired.
    enum class OrderStatus: std::uint8_t {
        New,
        PartiallyFilled,
        Filled,
        Canceled,
        Expired,
        ExpiredInMatch
    };

    constexpr auto enum_names(OrderStatus) noexcept {
        return std::to_array<std::string_view>({"NEW", "PARTIALLY_FILLED", "FILLED", "CANCELED", "EXPIRED", "EXPIRED_IN_MATCH"});
    }
}
