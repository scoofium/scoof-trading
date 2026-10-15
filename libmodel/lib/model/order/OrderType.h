#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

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

    // Its name, for reports and logs.
    [[nodiscard]]
    constexpr std::string_view to_string(const OrderType type) noexcept {
        switch (type) {
            case OrderType::Market:     return "market";
            case OrderType::Limit:      return "limit";
            case OrderType::StopMarket: return "stop market";
            case OrderType::StopLimit:  return "stop limit";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::OrderType>: scoof::NameFormatter<scoof::OrderType> {};
