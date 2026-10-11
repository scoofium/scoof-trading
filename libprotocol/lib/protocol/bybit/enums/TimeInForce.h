#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

    enum class TimeInForce: std::uint8_t {
        GTC,
        IOC,
        FOK,
        PostOnly,
        RPI
    };

    constexpr auto enum_names(TimeInForce) noexcept {
        return std::to_array<std::string_view>({"GTC", "IOC", "FOK", "PostOnly", "RPI"});
    }
}
