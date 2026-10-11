#pragma once

#include <optional>
#include <string>

#include "store/columns/InstrumentSource.h"
#include "store/columns/TimeColumns.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store {
    // A file of trades: one row per trade.
    //
    // Prices and quantities are taken from decimal, string, floating-point or integer columns,
    // each value rounded half away from zero to the precision given, as Fixed parses them.
    // Floating-point values are read as the shortest decimal that is the same double, 0.1 as
    // "0.1": the value the writer meant, not its binary approximation. Integers are values,
    // not raw units: 42 is 42.0.
    struct TradeColumns final {
        InstrumentSource instrument;
        TimeColumns time;
        std::string price = "price";
        std::string size = "size";
        // "buy" or "sell", in any case, or the first letter alone; null or empty for no
        // aggressor. No column at all means no aggressor for every trade.
        std::optional<std::string> aggressor = "side";
        // Instead of `aggressor`, when set: booleans, true when the buyer was the maker, so the
        // seller the aggressor, as Binance gives it ("is_buyer_maker", or "m").
        std::optional<std::string> buyer_maker;
        std::string trade_id = "trade_id"; // strings, or integers taken as their digits
        FixedPrecision price_precision = 0;
        FixedPrecision size_precision = 0;
    };
}
