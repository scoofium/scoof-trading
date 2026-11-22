#include "tsdb/table/TableSchemas.h"

namespace scoof::tsdb {
    TableSchema book_table_schema(const std::string_view name) {
        // As BookRows writes each line.
        return {.name = std::string(name),
                .columns = {{"instrument", ColumnType::symbol},
                            {"bids", ColumnType::float64_array},
                            {"asks", ColumnType::float64_array},
                            {"sequence", ColumnType::integer},
                            {"ts_local", ColumnType::time},
                            {"ts_venue", ColumnType::time}},
                .designated = "ts_venue"};
    }
}
