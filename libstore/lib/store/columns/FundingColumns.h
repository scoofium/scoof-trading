#pragma once

#include <optional>
#include <string>

#include "store/columns/InstrumentSource.h"
#include "store/columns/TimeColumns.h"
#include "store/columns/TimeUnit.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store {
    // A file of funding rates: one row per rate. Rates and mark prices are taken from their
    // columns as TradeColumns says of prices.
    //
    // A history of the rates charged, as venues give it (Binance's fundingRate, Bybit's funding
    // history), has no funding time apart from ts_event: every row is the rate charged then. A
    // recording of the venue's forecasts has one, later than ts_event until the rate settles.
    struct FundingColumns final {
        InstrumentSource instrument;
        TimeColumns time;
        std::string rate = "funding_rate";
        // When each rate is charged; none for every row's to be its ts_event.
        std::optional<std::string> funding_time{};
        TimeUnit funding_time_unit = TimeUnit::milliseconds;
        // The venue's mark price; a null or an empty value for none, as Binance leaves it in
        // its older rates. None at all for no mark price in any row.
        std::optional<std::string> mark_price = "mark_price";
        // Binance's and Bybit's rates have 8 digits at most; OKX's more, which are rounded.
        FixedPrecision rate_precision = 8;
        FixedPrecision price_precision = 0;
    };
}
