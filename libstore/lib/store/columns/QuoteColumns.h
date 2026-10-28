#pragma once

#include <string>

#include "model/schema/Schema.h"
#include "model/tick/QuoteTick.h"
#include "store/columns/InstrumentSource.h"
#include "store/columns/SchemaColumns.h"
#include "store/columns/TimeColumns.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store {
    // A file of best bid and ask quotes: one row per quote. The columns default to those
    // ParquetWriter writes of QuoteTick, its schema's fields; a file of another layout names its
    // own. Prices and sizes are taken from their columns as TradeColumns says.
    struct QuoteColumns final {
        InstrumentSource instrument = schema_instrument<QuoteTick>();
        TimeColumns time = schema_time<QuoteTick>();
        std::string bid_price{field_name<QuoteTick>("bid")};
        std::string ask_price{field_name<QuoteTick>("ask")};
        std::string bid_size{field_name<QuoteTick>("bid_size")};
        std::string ask_size{field_name<QuoteTick>("ask_size")};
        FixedPrecision price_precision = 0;
        FixedPrecision size_precision = 0;
    };
}
