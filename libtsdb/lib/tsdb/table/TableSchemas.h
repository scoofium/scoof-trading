#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "model/schema/Schema.h"
#include "tsdb/details/ColumnOf.h"
#include "tsdb/table/TableSchema.h"
#include "tsdb/table/TsdbTable.h"

namespace scoof::tsdb {
    namespace details {
        // Adds `T`'s field `I` to the columns, unless its table omits it.
        template<HasTsdbTable T, std::size_t I>
        void add_column(std::vector<TableColumn>& columns) {
            constexpr auto& field = std::get<I>(Schema<T>::fields);
            if constexpr (written<T>(field)) {
                columns.push_back({.name = std::string(field.name), .type = column_type<T>(field)});
            }
        }
    }

    // `T`'s table, named `name`, as write_row() writes its lines: a column a field it writes, of
    // the type it writes it as, through the same written() and column_type() as the lines, so
    // that the two cannot differ.
    template<HasTsdbTable T>
    [[nodiscard]]
    TableSchema table_schema(const std::string_view name) {
        TableSchema schema{.name = std::string(name), .designated = std::string(TsdbTable<T>::designated)};
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            (details::add_column<T, I>(schema.columns), ...);
        }(std::make_index_sequence<std::tuple_size_v<std::remove_cvref_t<decltype(Schema<T>::fields)>>>{});
        for (const std::string_view key: TsdbTable<T>::dedup_keys) {
            schema.keys.emplace_back(key);
        }
        return schema;
    }

    template<HasTsdbTable T>
    [[nodiscard]]
    TableSchema table_schema() {
        return table_schema<T>(TsdbTable<T>::table);
    }

    // BookRows' table, named `name`: the book of an instrument after each update, its sides of
    // two dimensions, prices then sizes, best first; no keys, as nothing tells two updates of
    // one time apart for certain.
    [[nodiscard]]
    TableSchema book_table_schema(std::string_view name);
}
