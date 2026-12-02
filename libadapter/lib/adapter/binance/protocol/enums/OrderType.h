#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "tools/protocol/NamedEnum.h"

namespace scoof::binance {
    using protocol::to_string;

    // An order's type. LIQUIDATION is Binance's own, closing a position it liquidates; the
    // stop and take-profit types are conditional orders.
    enum class OrderType: std::uint8_t {
        Limit,
        Market,
        Stop,
        StopMarket,
        TakeProfit,
        TakeProfitMarket,
        TrailingStopMarket,
        Liquidation
    };

    constexpr auto enum_names(OrderType) noexcept {
        return std::to_array<std::string_view>({"LIMIT", "MARKET", "STOP", "STOP_MARKET", "TAKE_PROFIT", "TAKE_PROFIT_MARKET", "TRAILING_STOP_MARKET", "LIQUIDATION"});
    }
}
