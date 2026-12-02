#pragma once

#include <chrono>

#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // A kline of GET /fapi/v1/klines, the latest of which may still be open.
    struct HistoricalKline final {
        std::chrono::milliseconds start{}; // its open time
        std::chrono::milliseconds end{};   // its close time: the last millisecond within it
        protocol::Decimal open{0, 0};
        protocol::Decimal high{0, 0};
        protocol::Decimal low{0, 0};
        protocol::Decimal close{0, 0};
        protocol::Decimal volume{0, 0}; // of the base asset
    };
}
