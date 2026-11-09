#pragma once

#include <cstddef>

#include "store/metadata/FileMetadata.h"
#include "tools/decimal/FixedValue.h"
#include "tools/str/CStringMap.h"

namespace scoof::store {
    // How a ParquetWriter lays out its file.
    struct ParquetWriterOptions final {
        // Rows kept in memory, then written as one row group: what a reader reads at a time.
        std::size_t row_group_rows = 64 * 1024;
        // The scale of decimal columns, by field name, for those whose values may come finer
        // than in the first row group, such as a price of an instrument whose tick size shrinks.
        // Every other decimal column takes the finest precision of the first row group's values.
        CStringMap<FixedPrecision> scales{};
        // What the file's footer keys to values, besides its columns: what is true of all of
        // its rows, as the instrument they are of (instrument_metadata()). Read back with
        // read_file_metadata().
        FileMetadata metadata{};
    };
}
