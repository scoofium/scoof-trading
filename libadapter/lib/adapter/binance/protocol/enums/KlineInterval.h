#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "tools/protocol/NamedEnum.h"

namespace scoof::binance {
    using protocol::to_string;

    // The intervals of klines, on the streams and over REST.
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
        Hour8,
        Hour12,
        Day1,
        Day3,
        Week1,
        Month1
    };

    constexpr auto enum_names(KlineInterval) noexcept {
        return std::to_array<std::string_view>({"1m", "3m", "5m", "15m", "30m", "1h", "2h", "4h", "6h", "8h", "12h", "1d", "3d", "1w", "1M"});
    }
}
