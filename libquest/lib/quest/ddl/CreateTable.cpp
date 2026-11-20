#include "quest/ddl/CreateTable.h"

#include <array>

namespace scoof::quest {
    std::string create_book_table(const std::string_view table, const TableOptions& options) {
        return std::format("CREATE TABLE IF NOT EXISTS \"{}\" (\"instrument\" SYMBOL, \"bids\" DOUBLE[][], \"asks\" DOUBLE[][], \"sequence\" LONG, "
                           "\"ts_local\" TIMESTAMP, \"ts_venue\" TIMESTAMP",
                           table)
             + details::table_end("ts_venue", std::array<std::string_view, 0>{}, options);
    }
}
