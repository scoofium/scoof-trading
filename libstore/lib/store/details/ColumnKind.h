#pragma once

#include <cstdint>

namespace scoof::store::details {
    // What a column's values are read as, which decides the Arrow types it may hold.
    enum class ColumnKind: std::uint8_t {
        time,    // TIMESTAMP, or integers in TimeColumns::integer_unit
        decimal, // decimals, strings, floating point or integers, as decimal text
        text,    // strings, or integers as their digits
        flag,    // booleans
    };
}
