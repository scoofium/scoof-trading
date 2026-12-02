#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // An entry of GET /fapi/v1/income, the account's profit and loss: of `income_type`
    // FUNDING_FEE, the funding a position of `symbol` paid (below zero) or was paid.
    struct Income final {
        std::string symbol; // empty for what is of no symbol, as a transfer
        std::string income_type;
        protocol::Decimal income{0, 0};
        std::string asset;
        std::chrono::milliseconds time{};
        std::uint64_t tran_id = 0;
    };
}
