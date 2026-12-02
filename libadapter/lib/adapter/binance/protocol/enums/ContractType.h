#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "tools/protocol/NamedEnum.h"

namespace scoof::binance {
    using protocol::to_string;

    // What a USDⓈ-M contract is: a perpetual, or a future delivered at the end of its quarter
    // (CURRENT_QUARTER, NEXT_QUARTER); TRADIFI_PERPETUAL is a perpetual of a stock, a commodity
    // or an index, which the docs do not list but exchangeInfo does.
    enum class ContractType: std::uint8_t {
        Perpetual,
        CurrentMonth,
        NextMonth,
        CurrentQuarter,
        NextQuarter,
        PerpetualDelivering,
        TradifiPerpetual
    };

    constexpr auto enum_names(ContractType) noexcept {
        return std::to_array<std::string_view>({"PERPETUAL", "CURRENT_MONTH", "NEXT_MONTH", "CURRENT_QUARTER", "NEXT_QUARTER", "PERPETUAL_DELIVERING", "TRADIFI_PERPETUAL"});
    }
}
