#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

    // The coin a spot market order's qty is in. Bybit sizes a market buy in the quote coin and
    // a market sell in the base one unless told otherwise.
    enum class MarketUnit: std::uint8_t {
        BaseCoin,
        QuoteCoin
    };

    constexpr auto enum_names(MarketUnit) noexcept {
        return std::to_array<std::string_view>({"baseCoin", "quoteCoin"});
    }
}
