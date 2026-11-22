#pragma once

#include <string>

#include "tsdb/table/ColumnType.h"

namespace scoof::tsdb {
    // A column of a table, as TableSchema lists them.
    struct TableColumn final {
        std::string name;
        ColumnType type{};

        friend bool operator==(const TableColumn&, const TableColumn&) = default;
    };
}
