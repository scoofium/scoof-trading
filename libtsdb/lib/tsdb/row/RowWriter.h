#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <limits>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "connect/ilp/IlpBuffer.h"
#include "connect/ilp/IlpDecimal.h"
#include "connect/ilp/IlpTimestamp.h"
#include "model/bar/BarType.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Timestamp.h"
#include "model/schema/Schema.h"
#include "tools/decimal/Fixed.h"
#include "tsdb/details/ColumnOf.h"
#include "tsdb/error/LineRefused.h"
#include "tsdb/error/TsdbError.h"
#include "tsdb/table/ColumnType.h"
#include "tsdb/table/TsdbTable.h"

namespace scoof::tsdb {
    namespace details {
        [[nodiscard]]
        inline ilp::IlpTimestamp ilp_time(const std::chrono::milliseconds since_epoch) noexcept {
            return ilp::IlpTimestamp{since_epoch};
        }

        template<typename V>
        [[nodiscard]]
        ilp::IlpTimestamp ilp_time(const V time) noexcept requires AnyTimestamp<V> {
            return ilp::IlpTimestamp{time.since_epoch()};
        }

        // The text of a value written as a symbol.
        template<typename V>
        [[nodiscard]]
        auto symbol_text(const V& value) {
            if constexpr (std::is_same_v<V, InstrumentId>) {
                return value.value();
            } else if constexpr (std::is_same_v<V, BarType>) {
                return value.to_string();
            } else if constexpr (std::is_enum_v<V>) {
                return to_string(value);
            } else {
                return value;
            }
        }

        template<typename V>
        void put_symbol(ilp::IlpBuffer& buffer, const std::string_view name, const V& value) {
            if constexpr (OptionalValue<V>::value) {
                if (value) {
                    put_symbol(buffer, name, *value);
                }
            } else {
                buffer.symbol(name, symbol_text(value));
            }
        }

        // Writes a column, as the type column_type_of() says it is, which its table's column is
        // made of too (table_schema()), so that the two cannot differ; telling `out_of_range` of
        // one it cannot write.
        template<typename V, typename OutOfRange>
        void put_column(ilp::IlpBuffer& buffer, const std::string_view name, const V& value, OutOfRange& out_of_range) {
            if constexpr (OptionalValue<V>::value) {
                if (value) {
                    put_column(buffer, name, *value, out_of_range); // none is null: the column is left out
                }
            } else {
                constexpr ColumnType type = column_type_of<V>(false);
                if constexpr (type == ColumnType::time) {
                    buffer.timestamp(name, ilp_time(value));
                } else if constexpr (type == ColumnType::decimal) {
                    buffer.decimal(name, ilp::IlpDecimal::of(value.raw(), value.precision()));
                } else if constexpr (type == ColumnType::flag) {
                    buffer.boolean(name, value);
                } else if constexpr (type == ColumnType::integer) {
                    if constexpr (std::is_unsigned_v<V> && sizeof(V) >= sizeof(std::int64_t)) {
                        if (value > static_cast<V>(std::numeric_limits<std::int64_t>::max())) {
                            return out_of_range(name);
                        }
                    }
                    buffer.int64(name, static_cast<std::int64_t>(value));
                } else {
                    static_assert(type == ColumnType::text, "symbols are put by put_symbol(), and no field is an array");
                    buffer.string(name, value);
                }
            }
        }

        // The index of `T`'s field `name`, which must be one.
        template<HasSchema T>
        consteval std::size_t field_index(const std::string_view name) {
            const auto names = field_names<T>();
            for (std::size_t i = 0; i < names.size(); ++i) {
                if (names[i] == name) {
                    return i;
                }
            }
            throw "not a field of the schema";
        }

        template<HasTsdbTable T, std::size_t I>
        void put_symbol_field(ilp::IlpBuffer& buffer, const T& item) {
            constexpr auto& field = std::get<I>(Schema<T>::fields);
            if constexpr (!written<T>(field)) {
                return;
            } else if constexpr (column_type<T>(field) == ColumnType::symbol) {
                put_symbol(buffer, field.name, field.get(item));
            }
        }

        template<HasTsdbTable T, std::size_t I, typename OutOfRange>
        void put_column_field(ilp::IlpBuffer& buffer, const T& item, OutOfRange& out_of_range) {
            constexpr auto& field = std::get<I>(Schema<T>::fields);
            if constexpr (!written<T>(field)) {
                return;
            } else if constexpr (column_type<T>(field) != ColumnType::symbol && I != field_index<T>(TsdbTable<T>::designated)) {
                put_column(buffer, field.name, field.get(item), out_of_range);
            }
        }
    }

    // Writes `item` to `buffer` as a line of `table`, a column for each field of its Schema,
    // under the field's name, as table_schema() describes the table:
    //
    // - instrument ids, bar types, enums (by the names their to_string() gives), and the text
    //   its TsdbTable names, as symbols;
    // - prices, sizes, rates and money as decimals, exact, at their own precisions;
    // - other text as strings, whole numbers as longs, flags as booleans, times as timestamps;
    // - its TsdbTable's designated field as the line's time; a field with no value is left
    //   out, null; one its TsdbTable omits, not written.
    //
    // The buffer must be of protocol v3, for the decimals. A line it refuses, as for a table's
    // name QuestDB does not take, is refused whole, with why.
    //
    // These encodings, v3's decimals and timestamps, as v2's arrays of BookRows, are QuestDB's
    // extensions of ILP: a backend of a database that takes v1 alone would choose them, here.
    template<HasTsdbTable T>
    [[nodiscard]]
    std::expected<void, TsdbError> write_row(ilp::IlpBuffer& buffer, const std::string_view table, const T& item) {
        constexpr auto FIELDS = std::tuple_size_v<std::remove_cvref_t<decltype(Schema<T>::fields)>>;
        constexpr auto& designated = std::get<details::field_index<T>(TsdbTable<T>::designated)>(Schema<T>::fields);
        static_assert(AnyTimestamp<FieldValue<T, std::remove_cvref_t<decltype(designated)>>>, "the designated field is a time every item has");

        buffer.table(table);
        std::string_view beyond; // the first field out of range, if any
        auto out_of_range = [&beyond](const std::string_view name) {
            if (beyond.empty()) {
                beyond = name;
            }
        };
        // Symbols first, as ILP has them.
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            (details::put_symbol_field<T, I>(buffer, item), ...);
            (details::put_column_field<T, I>(buffer, item, out_of_range), ...);
        }(std::make_index_sequence<FIELDS>{});
        if (!beyond.empty()) {
            buffer.discard_line();
            return std::unexpected(TsdbError{.errc = TsdbErrc::out_of_range, .detail = std::string(beyond)});
        }

        if (const auto written = buffer.at(details::ilp_time(designated.get(item))); !written) {
            return std::unexpected(line_refused(written.error()));
        }
        return {};
    }

    // The same, to the table its TsdbTable names.
    template<HasTsdbTable T>
    [[nodiscard]]
    std::expected<void, TsdbError> write_row(ilp::IlpBuffer& buffer, const T& item) {
        return write_row(buffer, TsdbTable<T>::table, item);
    }
}
