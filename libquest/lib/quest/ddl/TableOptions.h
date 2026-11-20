#pragma once

#include <cstdint>

#include "quest/ddl/Partition.h"

namespace scoof::quest {
    // How create_table() makes a table.
    struct TableOptions final {
        // Every decimal column's: a column has one scale, and instruments' precisions differ,
        // so it is one that holds any price, size or money of the model's exactly. QuestDB
        // keeps up to 38 digits in 16 bytes.
        std::uint8_t decimal_precision = 38;
        std::uint8_t decimal_scale = 18;
        Partition partition = Partition::day;
        // With its QuestTable's dedup keys, when it has any: a row sent again is kept once.
        bool dedup = true;
    };
}
