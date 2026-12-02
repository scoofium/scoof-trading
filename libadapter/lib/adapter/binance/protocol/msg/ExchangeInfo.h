#pragma once

#include <chrono>
#include <vector>

#include "adapter/binance/protocol/msg/SymbolInfo.h"

namespace scoof::binance {
    // GET /fapi/v1/exchangeInfo: every USDⓈ-M contract, at once.
    struct ExchangeInfo final {
        std::chrono::milliseconds server_time{};
        std::vector<SymbolInfo> symbols;
    };
}
