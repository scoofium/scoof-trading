#pragma once

#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "model/schema/Schema.h"
#include "tsdb/ddl/TableOptions.h"
#include "tsdb/details/ColumnOf.h"
#include "tsdb/table/TsdbTable.h"

// The statements are QuestDB's SQL, as its /exec takes them (SYMBOL, WAL, DEDUP UPSERT KEYS):
// another database speaking ILP would make its tables otherwise, or as lines come.
namespace scoof::tsdb {
    namespace details {
        [[nodiscard]]
        inline std::string sql_type(const ColumnType type, const TableOptions& options) {
            switch (type) {
                case ColumnType::symbol:  return "SYMBOL";
                case ColumnType::decimal: return std::format("DECIMAL({}, {})", options.decimal_precision, options.decimal_scale);
                case ColumnType::integer: return "LONG";
                case ColumnType::flag:    return "BOOLEAN";
                case ColumnType::text:    return "VARCHAR";
                case ColumnType::time:    return "TIMESTAMP";
            }
            return "?";
        }

        // Adds `T`'s field `I` to the columns, unless its table omits it.
        template<HasTsdbTable T, std::size_t I>
        void add_column(std::string& sql, bool& first, const TableOptions& options) {
            constexpr auto& field = std::get<I>(Schema<T>::fields);
            if constexpr (written<T>(field)) {
                sql += std::format("{}\"{}\" {}", std::exchange(first, false) ? "" : ", ", field.name, sql_type(column_type<T>(field), options));
            }
        }

        // The end of a CREATE TABLE after its columns: its designated timestamp, partitions,
        // WAL, which DEDUP needs, and the keys that make a row the same as another.
        template<typename Keys>
        [[nodiscard]]
        std::string table_end(const std::string_view designated, const Keys& dedup_keys, const TableOptions& options) {
            auto sql = std::format(") TIMESTAMP(\"{}\") PARTITION BY {} WAL", designated, to_string(options.partition));
            if (options.dedup && !dedup_keys.empty()) {
                sql += std::format(" DEDUP UPSERT KEYS(\"{}\"", designated);
                for (const std::string_view key: dedup_keys) {
                    sql += std::format(", \"{}\"", key);
                }
                sql += ")";
            }
            return sql + ";";
        }
    }

    // The CREATE TABLE of `T`'s table, named `table`, as write_row() writes its lines: made
    // before the first line, as ILP's tables made as they come would have decimals of 3 places
    // and no keys to keep a row sent again once. Kept if there is one already.
    template<HasTsdbTable T>
    [[nodiscard]]
    std::string create_table(const std::string_view table, const TableOptions& options = {}) {
        auto sql = std::format("CREATE TABLE IF NOT EXISTS \"{}\" (", table);
        bool first = true;
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            (details::add_column<T, I>(sql, first, options), ...);
        }(std::make_index_sequence<std::tuple_size_v<std::remove_cvref_t<decltype(Schema<T>::fields)>>>{});
        return sql + details::table_end(TsdbTable<T>::designated, TsdbTable<T>::dedup_keys, options);
    }

    template<HasTsdbTable T>
    [[nodiscard]]
    std::string create_table(const TableOptions& options = {}) {
        return create_table<T>(TsdbTable<T>::table, options);
    }

    // The CREATE TABLE of BookRows' table: the book of an instrument after each update, its
    // sides as DOUBLE[][], prices then sizes, best first; no keys, as nothing tells two updates
    // of one time apart for certain.
    [[nodiscard]]
    std::string create_book_table(std::string_view table, const TableOptions& options = {});
}
