#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::okx {
    using protocol::to_string;

    // How a position is margined.
    enum class MarginMode: std::uint8_t {
        Cross,
        Isolated
    };

    constexpr auto enum_names(MarginMode) noexcept {
        return std::to_array<std::string_view>({"cross", "isolated"});
    }
}
