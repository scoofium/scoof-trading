#pragma once

#include <vector>

#include "adapter/binance/protocol/msg/Income.h"

namespace scoof::binance {
    // GET /fapi/v1/income: oldest first.
    struct Incomes final {
        std::vector<Income> entries;
    };
}
