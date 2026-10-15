#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof {
    // Which way an order trades: buying the instrument, or selling it.
    enum class OrderSide: std::uint8_t {
        Buy,
        Sell,
    };

    [[nodiscard]]
    constexpr OrderSide opposite(const OrderSide side) noexcept {
        return side == OrderSide::Buy ? OrderSide::Sell : OrderSide::Buy;
    }

    // Its name, for reports and logs. The switch has no default, so that a side added to the
    // enum without a name is warned of.
    [[nodiscard]]
    constexpr std::string_view to_string(const OrderSide side) noexcept {
        switch (side) {
            case OrderSide::Buy:  return "buy";
            case OrderSide::Sell: return "sell";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::OrderSide>: scoof::NameFormatter<scoof::OrderSide> {};
