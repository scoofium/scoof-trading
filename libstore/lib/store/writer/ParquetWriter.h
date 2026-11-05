#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "model/bar/BarType.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Timestamp.h"
#include "model/schema/Schema.h"
#include "store/StoreError.h"
#include "store/details/ParquetSink.h"
#include "store/writer/ParquetWriterOptions.h"
#include "tools/decimal/DynamicFixed.h"

namespace scoof::store {
    // Writes items of `T` to a Parquet file, a row each, a column for each field of its model
    // Schema, under the field's name, in its order. Values are as other tools read them too:
    //
    // - instrument ids, bar types, ids and other text, and enums by the names their to_string()
    //   gives, as UTF-8 strings, each column of them dictionary encoded, so that a value the
    //   same in every row, as the instrument, costs next to nothing;
    // - whole numbers as INT64, delta encoded, as numbers counting up are;
    // - times as TIMESTAMP in milliseconds, UTC, delta encoded, as they only move on by a little;
    // - prices, sizes, rates and money as DECIMAL of 18 digits, stored as INT64, split by
    //   byte, each column at one scale: see ParquetWriterOptions::scales, and
    //   details::ParquetSink for how it is chosen.
    //
    // An optional field's column is nullable, and null where the item has no value. The rows of
    // one instrument make a file whose decimal columns have the precisions of its own.
    //
    // close() writes the file's footer, without which it cannot be read: call it, and see
    // whether it worked. Destroying a writer not closed closes it, and what goes wrong then is
    // lost.
    template<HasSchema T>
    class ParquetWriter final {
    public:
        // Opens `path` to write; one already there is replaced.
        [[nodiscard]]
        static std::expected<ParquetWriter, StoreError> create(const std::filesystem::path& path, ParquetWriterOptions options = {}) {
            auto sink = details::ParquetSink::create(path, columns(), std::move(options));
            if (!sink) {
                return std::unexpected(std::move(sink.error()));
            }
            return ParquetWriter(std::move(*sink));
        }

        ParquetWriter(ParquetWriter&&) noexcept = default;
        ParquetWriter& operator=(ParquetWriter&& other) noexcept {
            if (this != &other) {
                close_quietly();
                _sink = std::move(other._sink);
            }
            return *this;
        }
        ParquetWriter(const ParquetWriter&) = delete;
        ParquetWriter& operator=(const ParquetWriter&) = delete;

        ~ParquetWriter() {
            close_quietly();
        }

        // Adds `item` as a row; written with its row group. Fails when the row group fails to be
        // written, or a size beyond what a column holds; the file is to be given up then.
        [[nodiscard]]
        std::expected<void, StoreError> write(const T& item) {
            std::apply([&]<typename... F>(const F&... field) {
                std::size_t column = 0;
                (put(column++, field.get(item)), ...);
            }, Schema<T>::fields);
            return _sink->end_row();
        }

        // Writes the rows kept and the footer, and closes the file.
        [[nodiscard]]
        std::expected<void, StoreError> close() {
            return _sink->close();
        }

        // Rows written so far, in row groups or kept for the next.
        [[nodiscard]]
        std::uint64_t rows() const noexcept {
            return _sink->rows();
        }

    private:
        explicit ParquetWriter(std::unique_ptr<details::ParquetSink> sink) noexcept:
            _sink(std::move(sink)) {}

        // The column type of a field's value, none being of the value it may have.
        template<typename V>
        static constexpr details::ColumnType column_type() {
            if constexpr (OptionalValue<V>::value) {
                return column_type<typename V::value_type>();
            } else if constexpr (std::is_same_v<V, std::chrono::milliseconds> || AnyTimestamp<V>) {
                return details::ColumnType::time;
            } else if constexpr (DynamicFixed<V>) {
                return details::ColumnType::decimal;
            } else if constexpr (std::is_integral_v<V> && !std::is_same_v<V, bool>) {
                return details::ColumnType::integer;
            } else {
                static_assert(std::is_same_v<V, InstrumentId> || std::is_same_v<V, BarType> || std::is_same_v<V, std::string_view> || std::is_enum_v<V>,
                              "a value of a kind the Parquet writer does not know: flags and lists are not yet written");
                return details::ColumnType::text;
            }
        }

        static std::vector<details::ColumnSpec> columns() {
            return std::apply([]<typename... F>(const F&... field) {
                return std::vector<details::ColumnSpec>{
                    details::ColumnSpec{.name = std::string(field.name), .type = column_type<FieldValue<T, F>>(), .nullable = OptionalValue<FieldValue<T, F>>::value}...};
            }, Schema<T>::fields);
        }

        template<typename V>
        void put(const std::size_t column, const V& value) {
            if constexpr (OptionalValue<V>::value) {
                if (value) {
                    put(column, *value);
                } else {
                    _sink->null(column);
                }
            } else if constexpr (std::is_same_v<V, std::chrono::milliseconds>) {
                _sink->time(column, value);
            } else if constexpr (AnyTimestamp<V>) {
                _sink->time(column, value.since_epoch());
            } else if constexpr (DynamicFixed<V>) {
                // A quantity's raw value, unsigned, beyond what a column holds fails as any
                // value of more digits than it has: 18 nines is far below the signed limit.
                const auto raw = value.raw();
                using Rep = typename DynamicFixedTraits<V>::Rep;
                if constexpr (std::is_unsigned_v<Rep>) {
                    _sink->decimal(column, raw > static_cast<Rep>(std::numeric_limits<SignedFixedValue>::max()) ? std::numeric_limits<SignedFixedValue>::max() : static_cast<SignedFixedValue>(raw),
                                   value.precision());
                } else {
                    _sink->decimal(column, raw, value.precision());
                }
            } else if constexpr (std::is_integral_v<V> && !std::is_same_v<V, bool>) {
                // An unsigned value beyond what a signed column holds is no value of it.
                if constexpr (std::is_unsigned_v<V> && sizeof(V) >= sizeof(std::int64_t)) {
                    if (value > static_cast<V>(std::numeric_limits<std::int64_t>::max())) {
                        _sink->out_of_range(column);
                        return;
                    }
                }
                _sink->integer(column, static_cast<std::int64_t>(value));
            } else if constexpr (std::is_same_v<V, InstrumentId>) {
                _sink->text(column, value.value());
            } else if constexpr (std::is_same_v<V, BarType>) {
                _sink->text(column, value.to_string());
            } else if constexpr (std::is_enum_v<V>) {
                _sink->text(column, to_string(value));
            } else {
                _sink->text(column, value);
            }
        }

        void close_quietly() noexcept {
            if (_sink && !_sink->closed()) {
                static_cast<void>(_sink->close()); // no one to tell: see the class comment
            }
        }

        std::unique_ptr<details::ParquetSink> _sink;
    };
}
