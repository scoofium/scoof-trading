#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::okx {
    using protocol::to_string;

    // "net" in one-way mode; "long" or "short" in long/short mode.
    enum class PositionSide: std::uint8_t {
        Net,
        Long,
        Short
    };

    constexpr auto enum_names(PositionSide) noexcept {
        return std::to_array<std::string_view>({"net", "long", "short"});
    }
}
