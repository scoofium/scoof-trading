#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

    // How a trade's price moved against the previous trade's.
    enum class TickDirection: std::uint8_t {
        PlusTick,
        ZeroPlusTick,
        MinusTick,
        ZeroMinusTick
    };

    constexpr auto enum_names(TickDirection) noexcept {
        return std::to_array<std::string_view>({"PlusTick", "ZeroPlusTick", "MinusTick", "ZeroMinusTick"});
    }
}
