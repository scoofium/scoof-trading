#pragma once

#include <chrono>
#include <string>

#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // An asset of GET /fapi/v3/balance, the futures account's.
    struct AssetBalance final {
        std::string asset;
        protocol::Decimal balance{0, 0}; // the wallet's
        protocol::Decimal cross_wallet_balance{0, 0};
        protocol::Decimal available_balance{0, 0};
        std::chrono::milliseconds update_time{};
    };
}
