#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

    enum class OrderType: std::uint8_t {
        Market,
        Limit
    };

    constexpr auto enum_names(OrderType) noexcept {
        return std::to_array<std::string_view>({"Market", "Limit"});
    }
}
