#pragma once

#include <optional>
#include <string>

#include "model/schema/Schema.h"
#include "model/tick/TradeTick.h"
#include "store/columns/InstrumentSource.h"
#include "store/columns/SchemaColumns.h"
#include "store/columns/TimeColumns.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store {
    // A file of trades: one row per trade. The columns default to those ParquetWriter writes
    // of TradeTick, its schema's fields; a file of another layout names its own.
    //
    // Prices and quantities are taken from decimal, string, floating-point or integer columns,
    // each value rounded half away from zero to the precision given, as Fixed parses them.
    // Floating-point values are read as the shortest decimal that is the same double, 0.1 as
    // "0.1": the value the writer meant, not its binary approximation. Integers are values,
    // not raw units: 42 is 42.0.
    struct TradeColumns final {
        InstrumentSource instrument = schema_instrument<TradeTick>();
        TimeColumns time = schema_time<TradeTick>();
        std::string price{field_name<TradeTick>("price")};
        std::string size{field_name<TradeTick>("size")};
        // "buy" or "sell", in any case, or the first letter alone, or the model's names,
        // "buyer", "seller" and "none", as ParquetWriter writes them; null or empty for no
        // aggressor. No column at all means no aggressor for every trade.
        std::optional<std::string> aggressor{field_name<TradeTick>("aggressor")};
        // Instead of `aggressor`, when set: booleans, true when the buyer was the maker, so the
        // seller the aggressor, as Binance gives it ("is_buyer_maker", or "m").
        std::optional<std::string> buyer_maker;
        std::string trade_id{field_name<TradeTick>("trade_id")}; // strings, or integers taken as their digits
        FixedPrecision price_precision = 0;
        FixedPrecision size_precision = 0;
    };
}
