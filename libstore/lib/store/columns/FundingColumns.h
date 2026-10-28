#pragma once

#include <optional>
#include <string>

#include "model/funding/FundingRate.h"
#include "model/schema/Schema.h"
#include "store/columns/InstrumentSource.h"
#include "store/columns/SchemaColumns.h"
#include "store/columns/TimeColumns.h"
#include "store/columns/TimeUnit.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store {
    // A file of funding rates: one row per rate. The columns default to those ParquetWriter
    // writes of FundingRate, its schema's fields; a file of another layout names its own. Rates
    // and mark prices are taken from their columns as TradeColumns says of prices.
    //
    // A history of the rates charged, as venues give it (Binance's fundingRate, Bybit's funding
    // history), has no funding time apart from ts_event: every row is the rate charged then. A
    // recording of the venue's forecasts has one, later than ts_event until the rate settles.
    struct FundingColumns final {
        InstrumentSource instrument = schema_instrument<FundingRate>();
        TimeColumns time = schema_time<FundingRate>();
        std::string rate{field_name<FundingRate>("rate")};
        // When each rate is charged; none for every row's to be its ts_event.
        std::optional<std::string> funding_time{field_name<FundingRate>("funding_time")};
        TimeUnit funding_time_unit = TimeUnit::milliseconds;
        // The venue's mark price; a null or an empty value for none, as Binance leaves it in
        // its older rates. None at all for no mark price in any row.
        std::optional<std::string> mark_price{field_name<FundingRate>("mark_price")};
        // Binance's and Bybit's rates have 8 digits at most; OKX's more, which are rounded.
        FixedPrecision rate_precision = 8;
        FixedPrecision price_precision = 0;
    };
}
