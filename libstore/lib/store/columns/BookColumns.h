#pragma once

#include <optional>
#include <string>

#include "store/columns/InstrumentSource.h"
#include "store/columns/SchemaColumns.h"
#include "store/columns/TimeColumns.h"
#include "store/writer/BookRow.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store {
    // A file of order book updates by price level: one row per level changed, the rows of one
    // update together, as an exchange's depth stream is recorded. The columns default to those
    // BookWriter writes, BookRow's fields; a file of another layout names its own. An update is the run of rows
    // of one `sequence`, or, with no such column, of one ts_venue; a snapshot's rows are those
    // whose `kind` is `snapshot_kind`, and replace the book.
    //
    // Prices and sizes are taken from their columns as TradeColumns says. A level of size zero
    // is one that went.
    struct BookColumns final {
        InstrumentSource instrument = schema_instrument<BookRow>();
        TimeColumns time = schema_time<BookRow>();
        // "bid" or "ask", in any case, or "buy" and "sell", or the first letter alone.
        std::string side{field_name<BookRow>("side")};
        std::string price{field_name<BookRow>("price")};
        std::string size{field_name<BookRow>("size")};
        // What a row is of: `snapshot_kind` for a snapshot's, anything else for an update's.
        // No column at all means every row is an update's, to a book that starts empty.
        std::optional<std::string> kind{field_name<BookRow>("kind")};
        std::string snapshot_kind{BookRow::SNAPSHOT};
        // The venue's number of the update a row is of, increasing: integers, or their digits.
        std::optional<std::string> sequence{field_name<BookRow>("sequence")};
        FixedPrecision price_precision = 0;
        FixedPrecision size_precision = 0;
    };
}
