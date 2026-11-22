#pragma once

#include <array>
#include <cstddef>
#include <string_view>

#include "model/schema/Schema.h"

namespace scoof::tsdb {
    // How a type with a Schema is kept in a time-series database, beyond its fields: a
    // specialization, of the model's types in TsdbTables.h, has
    //
    // - `table`, the table's name by default;
    // - `designated`, the field that is the table's designated timestamp, which the database
    //   orders the rows by: a time the item always has, so ts_venue for what the venue timed,
    //   and never one filled in with another;
    // - `dedup_keys`, the fields besides it that tell one row from another, so that a batch
    //   sent again after its answer was lost is not kept twice (TableSchema's keys: QuestDB's
    //   DEDUP UPSERT KEYS); none where nothing does, as of quotes, which two may share with the
    //   same time;
    // - `symbols`, fields of text written as symbols, as values few and repeated are; instrument
    //   ids, bar types and enums are anyway;
    // - `omitted`, fields not written, as lists that another table holds the items of: named, so
    //   that a field of a kind ILP has no column for is left out only when said, never by itself.
    template<typename T>
    struct TsdbTable;

    // A type that can be written: one with a Schema, and a TsdbTable.
    template<typename T>
    concept HasTsdbTable = HasSchema<T> && requires {
        { TsdbTable<T>::table } -> std::convertible_to<std::string_view>;
        { TsdbTable<T>::designated } -> std::convertible_to<std::string_view>;
        TsdbTable<T>::dedup_keys.size();
        TsdbTable<T>::symbols.size();
        TsdbTable<T>::omitted.size();
    };

    // No names, for a TsdbTable's lists that have none.
    inline constexpr std::array<std::string_view, 0> NO_NAMES{};
}
