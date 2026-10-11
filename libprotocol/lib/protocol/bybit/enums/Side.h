#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

    enum class Side: std::uint8_t {
        Buy,
        Sell
    };

    constexpr auto enum_names(Side) noexcept {
        return std::to_array<std::string_view>({"Buy", "Sell"});
    }
}
