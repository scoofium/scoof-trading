#pragma once

#include <cstdint>

#include "protocol/common/DecimalText.h"

namespace scoof::okx {
    struct BookLevel final {
        protocol::Decimal price{0, 0};
        protocol::Decimal size{0, 0}; // zero in an update: the level is gone
        std::uint64_t orders = 0;     // at the level
    };
}
