#pragma once

// The columns of Binance order books as data/ records them, one file per symbol and hour, a
// level a row: a snapshot's rows first, then those of each depth update, numbered by
// final_update_id; the exchange's event time in milliseconds, the recorder's receive time in
// nanoseconds, the bare symbol, prices and quantities as text.

#include "store/columns/BookColumns.h"
#include "store/columns/TimeUnit.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store::examples {
    // SOLUSDT's precisions: prices in cents, quantities in thousandths.
    inline BookColumns binance_books(const FixedPrecision price_precision = 2, const FixedPrecision size_precision = 3) {
        BookColumns columns;
        columns.instrument.column = "symbol";
        columns.instrument.venue = "BINANCE";
        columns.time.ts_venue = "event_time";
        columns.time.ts_local = "received_time";
        columns.time.ts_local_unit = TimeUnit::nanoseconds;
        columns.size = "quantity";
        columns.kind = "event_type";
        columns.sequence = "final_update_id";
        columns.price_precision = price_precision;
        columns.size_precision = size_precision;
        return columns;
    }
}
