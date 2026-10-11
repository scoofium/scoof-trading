#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::okx {
    using protocol::to_string;

    // How an order is margined: cross or isolated margin, or not at all (cash).
    enum class TradeMode: std::uint8_t {
        Cross,
        Isolated,
        Cash,
        SpotIsolated
    };

    constexpr auto enum_names(TradeMode) noexcept {
        return std::to_array<std::string_view>({"cross", "isolated", "cash", "spot_isolated"});
    }
}
