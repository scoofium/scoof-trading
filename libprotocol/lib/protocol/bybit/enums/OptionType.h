#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

    enum class OptionType: std::uint8_t {
        Call,
        Put
    };

    constexpr auto enum_names(OptionType) noexcept {
        return std::to_array<std::string_view>({"Call", "Put"});
    }
}
