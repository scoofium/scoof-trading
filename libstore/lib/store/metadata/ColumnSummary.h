#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "store/metadata/ColumnTimes.h"

namespace scoof::store {
    // What a file's footer says of one of its columns, over every row group.
    struct ColumnSummary final {
        std::string name;
        // Its type, its logical one where it has one, as "TIMESTAMP(ms, UTC)", "DECIMAL(18, 2)",
        // "STRING", "INT(64, signed)"; else its physical one, as "INT64" or "DOUBLE".
        std::string type;
        // Of a DECIMAL column, its scale: the precision a reader not told one takes, as
        // BarReader does.
        std::optional<int> scale{};
        std::int64_t compressed_bytes = 0;
        std::int64_t uncompressed_bytes = 0;
        // The encodings of its chunks, each once, in their order of Parquet's names.
        std::vector<std::string> encodings{};
        // As Arrow names it: "zstd", "snappy", "uncompressed"; of its first chunk, nothing if none.
        std::string compression{};
        // Its nulls, when every row group's statistics count them.
        std::optional<std::int64_t> nulls{};
        // Of a TIMESTAMP column, its least and greatest, when every row group's statistics have
        // them and there is a row; of an older file, which kept times as plain integers, nothing.
        std::optional<ColumnTimes> times{};
    };
}
