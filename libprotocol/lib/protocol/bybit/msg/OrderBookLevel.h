#pragma once

#include "protocol/common/DecimalText.h"

namespace scoof::bybit {
    struct OrderBookLevel final {
        protocol::Decimal price{0, 0};
        protocol::Decimal size{0, 0}; // zero in a delta: the level is gone
    };
}
