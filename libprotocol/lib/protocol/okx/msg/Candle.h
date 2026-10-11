#pragma once

#include <chrono>

#include "protocol/common/DecimalText.h"

namespace scoof::okx {
    struct Candle final {
        std::chrono::milliseconds start{};
        protocol::Decimal open{0, 0};
        protocol::Decimal high{0, 0};
        protocol::Decimal low{0, 0};
        protocol::Decimal close{0, 0};
        protocol::Decimal volume{0, 0};           // in the base currency, or for derivatives contracts
        protocol::Decimal volume_ccy{0, 0};       // in the quote currency, or for derivatives the base
        protocol::Decimal volume_ccy_quote{0, 0}; // in the quote currency
        bool confirm = false;                     // whether the candle has closed
    };
}
