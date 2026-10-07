#pragma once

#include <cstdint>
#include <string>

namespace scoof::store {
    enum class StoreErrc: std::uint8_t {
        open_failed,             // the file could not be opened, or is not a Parquet file
        read_failed,             // reading or decoding it failed partway, e.g. it is truncated
        missing_column,          // a column the reader was told to read is not in the file
        unsupported_column_type, // a column holds a type the reader cannot take its field from
        null_value,              // a column the field needs a value from holds a null
        invalid_value,           // a value outside its field's range or precision, or not one of it
        time_went_backwards,     // a ts_event before the one of the row before
    };

    // Why a reader could not open its file, or stopped before its end.
    struct StoreError final {
        StoreErrc errc = StoreErrc::open_failed;
        std::string detail; // what and where: the column, the row, Arrow's message
    };
}
