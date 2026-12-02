#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "tools/protocol/NamedEnum.h"

namespace scoof::binance {
    using protocol::to_string;

    // Which position an order or a fill is of: BOTH in one-way mode, the only one the adapter
    // trades; LONG or SHORT in hedge mode.
    enum class PositionSide: std::uint8_t {
        Both,
        Long,
        Short
    };

    constexpr auto enum_names(PositionSide) noexcept {
        return std::to_array<std::string_view>({"BOTH", "LONG", "SHORT"});
    }
}
