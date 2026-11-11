#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "store/csv/CsvTimes.h"

namespace scoof::store {
    // What a CSV dump of Parquet files writes.
    struct CsvDumpOptions final {
        // The columns, by name, in their order; every column of the first file, in its order,
        // if none.
        std::vector<std::string> columns{};
        // The most rows written, of all the files together; all of them if none.
        std::optional<std::uint64_t> head{};
        // Whether a first line names the columns.
        bool header = true;
        CsvTimes times = CsvTimes::iso;
    };
}
