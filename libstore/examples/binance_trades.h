#pragma once

#include "store/columns/TimeUnit.h"
#include "store/columns/TradeColumns.h"

// The columns of Binance trades as data/ records them, one file per symbol and hour: the
// exchange's trade time in milliseconds, the recorder's receive time in nanoseconds, the bare
// symbol, prices and quantities as text, and is_buyer_maker for the aggressor.


namespace scoof::store::examples {
    // SOLUSDT's precisions: prices in cents, quantities in thousandths.
    inline TradeColumns binance_trades(const FixedPrecision price_precision = 2, const FixedPrecision size_precision = 3) {
        TradeColumns columns;
        columns.instrument.column = "symbol";
        columns.instrument.venue = "BINANCE";
        columns.time.ts_venue = "trade_time";
        columns.time.ts_local = "received_time";
        columns.time.ts_local_unit = TimeUnit::nanoseconds;
        columns.size = "quantity";
        columns.buyer_maker = "is_buyer_maker";
        columns.price_precision = price_precision;
        columns.size_precision = size_precision;
        return columns;
    }
}
