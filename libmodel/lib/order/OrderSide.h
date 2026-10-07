#pragma once

#include <cstdint>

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
}
