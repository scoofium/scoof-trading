#pragma once

#include <string>

#include "model/liquidation/Liquidation.h"
#include "model/schema/Schema.h"
#include "store/columns/InstrumentSource.h"
#include "store/columns/SchemaColumns.h"
#include "store/columns/TimeColumns.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store {
    // A file of liquidations: one row per position liquidated. The columns default to those
    // ParquetWriter writes of Liquidation, its schema's fields; a file of another layout names
    // its own. Prices and sizes are taken from their columns as TradeColumns says.
    struct LiquidationColumns final {
        InstrumentSource instrument = schema_instrument<Liquidation>();
        TimeColumns time = schema_time<Liquidation>();
        // The side of the position liquidated, as the model names it: "long" or "short".
        std::string side{field_name<Liquidation>("side")};
        std::string price{field_name<Liquidation>("price")}; // the bankruptcy price
        std::string size{field_name<Liquidation>("size")};
        FixedPrecision price_precision = 0;
        FixedPrecision size_precision = 0;
    };
}
