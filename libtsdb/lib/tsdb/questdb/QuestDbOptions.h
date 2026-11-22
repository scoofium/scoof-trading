#pragma once

#include <cstdint>

#include "tsdb/questdb/Partition.h"

namespace scoof::tsdb::questdb {
    // How the QuestDB backend makes a table (create_table()).
    struct QuestDbOptions final {
        // Every decimal column's: a column has one scale, and instruments' precisions differ,
        // so it is one that holds any price, size or money of the model's exactly. QuestDB
        // keeps up to 38 digits in 16 bytes.
        std::uint8_t decimal_precision = 38;
        std::uint8_t decimal_scale = 18;
        Partition partition = Partition::day;
        // With the table's keys, when it has any, as its DEDUP UPSERT KEYS: a row sent again,
        // after its answer was lost, is kept once.
        bool dedup = true;
    };
}
