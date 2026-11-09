#pragma once

#include <optional>
#include <string>

#include "model/bar/Bar.h"
#include "model/schema/Schema.h"
#include "store/columns/SchemaColumns.h"
#include "store/columns/TimeColumns.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store {
    // A file of bars: one row per bar, of the one BarType the reader is given. The columns
    // default to those ParquetWriter writes of Bar, its schema's fields, as the downloader writes
    // its days of bars; a file of another layout names its own.
    //
    // Prices and volumes are taken from their columns as TradeColumns says of prices and sizes.
    // A precision not given is that of the file: the scale of the column's decimals, which a
    // column of any other type has none of, so that the file is refused. The prices share one,
    // as a bar's prices must, the finest of their four columns', which ParquetWriter writes at
    // one scale but a file of another writer need not.
    struct BarColumns final {
        // Each bar's type, written as BarType::to_string() writes it, which must be the
        // reader's; none for a file of no such column, whose every row is taken to be of it.
        std::optional<std::string> bar_type{field_name<Bar>("bar_type")};
        TimeColumns time = schema_time<Bar>();
        std::string open{field_name<Bar>("open")};
        std::string high{field_name<Bar>("high")};
        std::string low{field_name<Bar>("low")};
        std::string close{field_name<Bar>("close")};
        std::string volume{field_name<Bar>("volume")};
        std::optional<FixedPrecision> price_precision{};
        std::optional<FixedPrecision> size_precision{};
    };
}
