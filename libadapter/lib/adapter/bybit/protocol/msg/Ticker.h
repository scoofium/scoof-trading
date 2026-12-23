#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "adapter/bybit/protocol/enums/UpdateType.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::bybit {
    // A push of topic "tickers.<symbol>". A delta has only the fields that changed, so every
    // field but the symbol may be absent; which ones a snapshot has depends on the category.
    // Only the mark price and the funding are read: the quotes come from the books, and the 24
    // hour statistics and the greeks have no use here.
    struct Ticker final {
        std::string symbol;
        UpdateType type = UpdateType::Snapshot;
        std::chrono::milliseconds ts{};

        std::optional<protocol::Decimal> mark_price;
        std::optional<protocol::Decimal> funding_rate;
        std::optional<std::chrono::milliseconds> next_funding_time;
    };
}
