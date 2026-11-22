#pragma once

#include <string>

#include "tsdb/questdb/QuestDbOptions.h"
#include "tsdb/table/TableSchema.h"

namespace scoof::tsdb::questdb {
    // The CREATE TABLE IF NOT EXISTS of `table`, in QuestDB's SQL, as its /exec takes it: each
    // column of QuestDB's type for it (SYMBOL, DECIMAL, DOUBLE[][]...), its designated timestamp,
    // partitioned, WAL, and its keys as DEDUP UPSERT KEYS. Made before the first line, as
    // QuestDB's own tables of lines would have decimals of 3 places and no keys to keep a row
    // sent again once. Kept if there is one already.
    [[nodiscard]]
    std::string create_table(const TableSchema& table, const QuestDbOptions& options = {});
}
