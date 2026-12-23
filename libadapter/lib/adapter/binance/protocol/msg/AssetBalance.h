#pragma once

#include <string>

#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // An asset of GET /fapi/v3/balance, the futures account's.
    struct AssetBalance final {
        std::string asset;
        protocol::Decimal balance{0, 0}; // the wallet's
    };
}
