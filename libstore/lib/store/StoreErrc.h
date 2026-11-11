#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::store {
    enum class StoreErrc: std::uint8_t {
        open_failed,             // the file could not be opened, or is not a Parquet file
        read_failed,             // reading or decoding it failed partway, e.g. it is truncated
        missing_column,          // a column the reader was told to read is not in the file
        unsupported_column_type, // a column holds a type the reader cannot take its field from
        null_value,              // a column the field needs a value from holds a null
        invalid_value,           // a value outside its field's range or precision, or not one of it
        time_went_backwards,     // a ts_venue before the one of the row before
        write_failed,            // writing a file failed: the disk, or Arrow's writer
        columns_differ,          // a file of other columns than the one before it, read as one with it
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const StoreErrc errc) noexcept {
        switch (errc) {
            case StoreErrc::open_failed:             return "open failed";
            case StoreErrc::read_failed:             return "read failed";
            case StoreErrc::missing_column:          return "missing column";
            case StoreErrc::unsupported_column_type: return "unsupported column type";
            case StoreErrc::null_value:              return "null value";
            case StoreErrc::invalid_value:           return "invalid value";
            case StoreErrc::time_went_backwards:     return "time went backwards";
            case StoreErrc::write_failed:            return "write failed";
            case StoreErrc::columns_differ:          return "columns differ";
        }
        return "?";
    }
}
