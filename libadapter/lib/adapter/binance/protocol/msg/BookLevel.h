#pragma once

#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // A level of a book: of a snapshot, or of a change, whose size is the level's new one.
    struct BookLevel final {
        protocol::Decimal price{0, 0};
        protocol::Decimal size{0, 0}; // zero in a change: the level is gone
    };
}
