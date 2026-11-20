#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include "adapter/bybit/protocol/enums/TickDirection.h"
#include "adapter/bybit/protocol/enums/UpdateType.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::bybit {
    // A push of topic "tickers.<symbol>". A delta has only the fields that changed, so every
    // field but the symbol may be absent; which ones a snapshot has depends on the category.
    // Options name the best bid and ask "bidPrice" and "askPrice"; they are read into bid1 and
    // ask1 here, and the greeks are not read.
    struct Ticker final {
        std::string symbol;
        UpdateType type = UpdateType::Snapshot;
        std::chrono::milliseconds ts{};
        std::uint64_t cross_seq = 0; // 0 if absent

        std::optional<TickDirection> tick_direction;
        std::optional<protocol::Decimal> last_price;
        std::optional<protocol::Decimal> bid1_price;
        std::optional<protocol::Decimal> bid1_size;
        std::optional<protocol::Decimal> ask1_price;
        std::optional<protocol::Decimal> ask1_size;
        std::optional<protocol::Decimal> prev_price_24h;
        std::optional<protocol::Decimal> price_24h_pcnt;
        std::optional<protocol::Decimal> high_price_24h;
        std::optional<protocol::Decimal> low_price_24h;
        std::optional<protocol::Decimal> turnover_24h;
        std::optional<protocol::Decimal> volume_24h;
        std::optional<protocol::Decimal> mark_price;
        std::optional<protocol::Decimal> index_price;
        std::optional<protocol::Decimal> usd_index_price; // spot
        std::optional<protocol::Decimal> open_interest;
        std::optional<protocol::Decimal> open_interest_value;
        std::optional<protocol::Decimal> funding_rate;
        std::optional<std::chrono::milliseconds> next_funding_time;
    };
}
