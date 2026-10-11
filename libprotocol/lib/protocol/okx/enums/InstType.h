#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::okx {
    using protocol::to_string;

    // The kind of instrument, as OKX groups them; also which instruments a private
    // channel covers.
    enum class InstType: std::uint8_t {
        Spot,
        Margin,
        Swap,
        Futures,
        Option
    };

    constexpr auto enum_names(InstType) noexcept {
        return std::to_array<std::string_view>({"SPOT", "MARGIN", "SWAP", "FUTURES", "OPTION"});
    }
}
