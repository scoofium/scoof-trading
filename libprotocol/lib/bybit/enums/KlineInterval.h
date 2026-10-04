#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace scoof::bybit {
    enum class KlineInterval: std::uint8_t {
        Minute1,
        Minute3,
        Minute5,
        Minute15,
        Minute30,
        Hour1,
        Hour2,
        Hour4,
        Hour6,
        Hour12,
        Day,
        Week,
        Month
    };

    constexpr auto enum_names(KlineInterval) noexcept {
        return std::to_array<std::string_view>({"1", "3", "5", "15", "30", "60", "120", "240", "360", "720", "D", "W", "M"});
    }

    [[nodiscard]]
    constexpr std::string_view to_string(const KlineInterval value) noexcept {
        return enum_names(value)[static_cast<std::size_t>(value)];
    }
}
