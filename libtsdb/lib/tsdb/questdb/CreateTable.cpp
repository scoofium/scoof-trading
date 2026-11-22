#include "tsdb/questdb/CreateTable.h"

#include <format>
#include <utility>

namespace scoof::tsdb::questdb {
    namespace {
        [[nodiscard]]
        std::string sql_type(const ColumnType type, const QuestDbOptions& options) {
            switch (type) {
                case ColumnType::symbol:        return "SYMBOL";
                case ColumnType::decimal:       return std::format("DECIMAL({}, {})", options.decimal_precision, options.decimal_scale);
                case ColumnType::integer:       return "LONG";
                case ColumnType::flag:          return "BOOLEAN";
                case ColumnType::text:          return "VARCHAR";
                case ColumnType::time:          return "TIMESTAMP";
                case ColumnType::float64_array: return "DOUBLE[][]";
            }
            return "?";
        }
    }

    std::string create_table(const TableSchema& table, const QuestDbOptions& options) {
        auto sql = std::format("CREATE TABLE IF NOT EXISTS \"{}\" (", table.name);
        bool first = true;
        for (const auto& column: table.columns) {
            sql += std::format("{}\"{}\" {}", std::exchange(first, false) ? "" : ", ", column.name, sql_type(column.type, options));
        }
        // WAL, which DEDUP needs.
        sql += std::format(") TIMESTAMP(\"{}\") PARTITION BY {} WAL", table.designated, to_string(options.partition));
        if (options.dedup && !table.keys.empty()) {
            sql += std::format(" DEDUP UPSERT KEYS(\"{}\"", table.designated);
            for (const auto& key: table.keys) {
                sql += std::format(", \"{}\"", key);
            }
            sql += ")";
        }
        return sql + ";";
    }
}
