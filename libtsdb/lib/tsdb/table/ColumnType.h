#pragma once

#include <cstdint>

namespace scoof::tsdb {
    // What a column holds, which a field's line and its table's column agree on; each database
    // names its own types for them, as the QuestDB backend does (questdb/CreateTable.h).
    enum class ColumnType: std::uint8_t {
        symbol,        // text of few values, repeated, as an instrument or a side: ILP's tags
        decimal,       // exact, at the value's own precision
        integer,       // a whole number, signed, of 64 bits
        flag,          // true or false
        text,
        time,          // a moment, UTC
        float64_array, // doubles of two dimensions: a book's side, its prices then its sizes
    };
}
