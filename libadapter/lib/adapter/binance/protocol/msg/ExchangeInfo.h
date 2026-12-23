#pragma once

#include <vector>

#include "adapter/binance/protocol/msg/SymbolInfo.h"

namespace scoof::binance {
    // GET /fapi/v1/exchangeInfo: every USDⓈ-M contract, at once.
    struct ExchangeInfo final {
        std::vector<SymbolInfo> symbols;
    };
}
