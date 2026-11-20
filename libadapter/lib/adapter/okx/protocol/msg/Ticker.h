#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "adapter/okx/protocol/enums/InstType.h"
#include "adapter/okx/protocol/msg/Push.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // The last trade, best bid and ask, and 24 hour statistics of an instrument, from channel
    // "tickers". Fields OKX leaves empty, such as the bid of a book without bids, are absent.
    struct Ticker final {
        InstType inst_type = InstType::Spot;
        std::string inst_id;
        std::optional<protocol::Decimal> last_price;
        std::optional<protocol::Decimal> last_size;
        std::optional<protocol::Decimal> ask_price;
        std::optional<protocol::Decimal> ask_size;
        std::optional<protocol::Decimal> bid_price;
        std::optional<protocol::Decimal> bid_size;
        std::optional<protocol::Decimal> open_24h;
        std::optional<protocol::Decimal> high_24h;
        std::optional<protocol::Decimal> low_24h;
        std::optional<protocol::Decimal> volume_ccy_24h; // in the quote currency, or for derivatives the base
        std::optional<protocol::Decimal> volume_24h;     // in the base currency, or for derivatives contracts
        std::chrono::milliseconds ts{};
    };

    using TickerUpdate = Push<Ticker>;
}
