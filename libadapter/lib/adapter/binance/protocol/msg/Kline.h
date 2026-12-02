#pragma once

#include <chrono>
#include <cstdint>

#include "adapter/binance/protocol/enums/KlineInterval.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // A kline of a push, still open until `closed`.
    struct Kline final {
        std::chrono::milliseconds start{}; // its open time
        std::chrono::milliseconds end{};   // its close time: the last millisecond within it
        KlineInterval interval = KlineInterval::Minute1;
        protocol::Decimal open{0, 0};
        protocol::Decimal close{0, 0};
        protocol::Decimal high{0, 0};
        protocol::Decimal low{0, 0};
        protocol::Decimal volume{0, 0}; // of the base asset
        std::uint64_t trades = 0;
        bool closed = false;
    };
}
