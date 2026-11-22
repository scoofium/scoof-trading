#pragma once

#include <string>
#include <vector>

#include "tsdb/table/TableColumn.h"

namespace scoof::tsdb {
    // A table as data, which a backend makes as its database's DDL says (TableMaker): its name,
    // its columns in the order lines write them, the column that is its designated time, which
    // the database orders its rows by, and its keys, the columns besides that tell one row from
    // another, so that a row sent again is kept once where the database can do so. QuestDB makes
    // them its DEDUP UPSERT KEYS; a database of tags would make them tags.
    struct TableSchema final {
        std::string name;
        std::vector<TableColumn> columns{};
        std::string designated{};
        std::vector<std::string> keys{};

        friend bool operator==(const TableSchema&, const TableSchema&) = default;
    };
}
