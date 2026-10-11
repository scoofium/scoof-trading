#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::okx {
    using protocol::to_string;

    // For a trade, the taker's.
    enum class Side: std::uint8_t {
        Buy,
        Sell
    };

    constexpr auto enum_names(Side) noexcept {
        return std::to_array<std::string_view>({"buy", "sell"});
    }
}
