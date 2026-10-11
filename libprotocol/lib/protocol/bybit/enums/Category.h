#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

    // The product line: which WebSocket endpoint a public topic is on, and what a private
    // update is about.
    enum class Category: std::uint8_t {
        Spot,
        Linear,
        Inverse,
        Option
    };

    constexpr auto enum_names(Category) noexcept {
        return std::to_array<std::string_view>({"spot", "linear", "inverse", "option"});
    }
}
