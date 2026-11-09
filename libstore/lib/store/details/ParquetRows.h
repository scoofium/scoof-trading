#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <arrow/record_batch.h>
#include <parquet/arrow/reader.h>

#include "store/StoreError.h"
#include "store/columns/TimeUnit.h"
#include "store/details/ColumnKind.h"

namespace scoof::store::details {
    // The rows of a Parquet file, one at a time, of the columns asked for only, read a row
    // group at a time, so that files of any size take the memory of their largest row group. What the
    // readers of each kind of row share; Arrow stays behind it.
    class ParquetRows final {
    public:
        // Opens `path`, to read `columns` of it, which the value functions name by their
        // position in it; each read as its `kinds` says, which must be as long.
        [[nodiscard]]
        static std::expected<std::unique_ptr<ParquetRows>, StoreError> open(const std::filesystem::path& path, std::vector<std::string> columns, const std::vector<ColumnKind>& kinds);

        ParquetRows(const ParquetRows&) = delete;
        ParquetRows& operator=(const ParquetRows&) = delete;
        ~ParquetRows();

        // Moves to the next row: true if there is one, false at the end of the file.
        [[nodiscard]]
        std::expected<bool, StoreError> advance();

        // The scale of `column`, if the file holds it as decimals: the digits after the point
        // of every value of it, as ParquetWriter writes DECIMAL columns at one scale each.
        [[nodiscard]]
        std::optional<std::int32_t> decimal_scale(const std::size_t column) const noexcept {
            return _scales[column];
        }

        // The current row's position in the file, from 0.
        [[nodiscard]]
        std::uint64_t row() const noexcept {
            return _row;
        }

        // The current row's values. Each but is_null() fails for a null; the views last until
        // the next call.
        [[nodiscard]]
        bool is_null(std::size_t column) const;

        [[nodiscard]]
        std::expected<std::chrono::milliseconds, StoreError> time(std::size_t column, TimeUnit integer_unit) const;

        [[nodiscard]]
        std::expected<std::string_view, StoreError> decimal_text(std::size_t column) const;

        [[nodiscard]]
        std::expected<std::string_view, StoreError> text(std::size_t column) const;

        [[nodiscard]]
        std::expected<bool, StoreError> flag(std::size_t column) const;

        // Where a value is: its array and its position in it.
        struct Value final {
            const arrow::Array* array;
            std::int64_t index;
        };

        // An error about the current row's value in `column`.
        [[nodiscard]]
        StoreError error_at(std::size_t column, StoreErrc errc, std::string_view what) const;

    private:
        ParquetRows(std::vector<std::string> columns, std::vector<std::optional<std::int32_t>> scales, std::vector<int> slots, std::vector<int> leaves,
                    std::unique_ptr<parquet::arrow::FileReader> file);

        [[nodiscard]]
        std::expected<Value, StoreError> value_of(std::size_t column) const;

        std::vector<std::string> _columns;
        std::vector<std::optional<std::int32_t>> _scales; // each column's, of those of decimals
        std::vector<int> _slots; // each column's position in a batch, which has each but once
        std::unique_ptr<parquet::arrow::FileReader> _file; // before _batches, so destroyed after it: _batches reads from it
        std::vector<int> _leaves; // the Parquet columns read
        int _next_group = 0;      // the row group to read once _batches is through
        std::unique_ptr<arrow::RecordBatchReader> _batches; // of one row group; none between two, and at the ends
        std::shared_ptr<arrow::RecordBatch> _batch;
        std::int64_t _in_batch = -1; // the current row's position in _batch
        std::uint64_t _row = 0;
        bool _started = false;
        mutable std::string _scratch; // decimal_text() and text() of values not stored as text
    };
}
