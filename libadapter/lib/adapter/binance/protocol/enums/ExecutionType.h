#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "tools/protocol/NamedEnum.h"

namespace scoof::binance {
    using protocol::to_string;

    // What an ORDER_TRADE_UPDATE reports: CALCULATED is a liquidation's fill, AMENDMENT a
    // modification.
    enum class ExecutionType: std::uint8_t {
        New,
        Canceled,
        Calculated,
        Expired,
        Trade,
        Amendment
    };

    constexpr auto enum_names(ExecutionType) noexcept {
        return std::to_array<std::string_view>({"NEW", "CANCELED", "CALCULATED", "EXPIRED", "TRADE", "AMENDMENT"});
    }
}
