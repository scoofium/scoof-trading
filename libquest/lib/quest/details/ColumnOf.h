#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string_view>
#include <type_traits>

#include "model/bar/BarType.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Timestamp.h"
#include "model/schema/Schema.h"
#include "quest/table/QuestTable.h"
#include "tools/decimal/Fixed.h"

namespace scoof::quest::details {
    // What a field is written as, which its line and its table's column agree on.
    enum class ColumnType: std::uint8_t {
        symbol,
        decimal,
        integer,
        flag,
        text,
        time,
    };

    // The column a field's value `V` is written as, none being of the value it may have; a
    // value of text that its table names a symbol is one.
    template<typename V>
    constexpr ColumnType column_type_of(const bool named_symbol) {
        if constexpr (OptionalValue<V>::value) {
            return column_type_of<typename V::value_type>(named_symbol);
        } else if constexpr (std::is_same_v<V, InstrumentId> || std::is_same_v<V, BarType> || std::is_enum_v<V>) {
            return ColumnType::symbol;
        } else if constexpr (AnyTimestamp<V> || std::is_same_v<V, std::chrono::milliseconds>) {
            return ColumnType::time;
        } else if constexpr (AnyFixed<V>) {
            return ColumnType::decimal;
        } else if constexpr (std::is_same_v<V, bool>) {
            return ColumnType::flag;
        } else if constexpr (std::is_integral_v<V>) {
            // ILP's whole numbers are signed 64-bit: an unsigned one beyond is refused as written.
            return ColumnType::integer;
        } else {
            static_assert(std::is_same_v<V, std::string_view>, "a value of a kind ILP is not written of: lists are written by their own writers");
            return named_symbol ? ColumnType::symbol : ColumnType::text;
        }
    }

    // Whether `T`'s `field` is written at all.
    template<HasQuestTable T, typename F>
    constexpr bool written(const F& field) {
        return !std::ranges::contains(QuestTable<T>::omitted, field.name);
    }

    // The column `T`'s `field` is written as.
    template<HasQuestTable T, typename F>
    constexpr ColumnType column_type(const F& field) {
        return column_type_of<FieldValue<T, F>>(std::ranges::contains(QuestTable<T>::symbols, field.name));
    }
}
