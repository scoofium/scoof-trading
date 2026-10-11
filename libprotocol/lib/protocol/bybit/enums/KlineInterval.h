#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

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
}
