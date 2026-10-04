#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace scoof::bybit {
    enum class OrderType: std::uint8_t {
        Market,
        Limit
    };

    constexpr auto enum_names(OrderType) noexcept {
        return std::to_array<std::string_view>({"Market", "Limit"});
    }
}
