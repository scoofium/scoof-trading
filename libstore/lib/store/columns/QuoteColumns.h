#pragma once

#include <string>

#include "store/columns/InstrumentSource.h"
#include "store/columns/TimeColumns.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store {
    // A file of best bid and ask quotes: one row per quote.
    // Prices and sizes are taken from their columns as TradeColumns says.
    struct QuoteColumns final {
        InstrumentSource instrument;
        TimeColumns time;
        std::string bid_price = "bid_price";
        std::string ask_price = "ask_price";
        std::string bid_size = "bid_size";
        std::string ask_size = "ask_size";
        FixedPrecision price_precision = 0;
        FixedPrecision size_precision = 0;
    };
}
