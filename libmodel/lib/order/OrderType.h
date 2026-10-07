#pragma once

#include <cstdint>

namespace scoof {
    // How an order trades.
    enum class OrderType: std::uint8_t {
        Market,     // at once, at the best prices there are
        Limit,      // at its price or better
        StopMarket, // as a market order, once the market reaches its trigger price
        StopLimit,  // as a limit order, once the market reaches its trigger price
    };

    // Whether orders of `type` have a limit price.
    [[nodiscard]]
    constexpr bool has_price(const OrderType type) noexcept {
        return type == OrderType::Limit || type == OrderType::StopLimit;
    }

    // Whether orders of `type` wait for a trigger price.
    [[nodiscard]]
    constexpr bool has_trigger(const OrderType type) noexcept {
        return type == OrderType::StopMarket || type == OrderType::StopLimit;
    }
}
