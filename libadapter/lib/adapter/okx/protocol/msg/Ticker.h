#pragma once

#include <optional>
#include <string>

#include "adapter/okx/protocol/msg/Push.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // The last trade's price of an instrument, from channel "tickers", absent where OKX leaves it
    // empty. The best bid and ask come from the books, and the 24 hour statistics are not read.
    struct Ticker final {
        std::string inst_id;
        std::optional<protocol::Decimal> last_price;
    };

    using TickerUpdate = Push<Ticker>;
}
