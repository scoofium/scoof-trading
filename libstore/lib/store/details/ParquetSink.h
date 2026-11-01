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

#include "store/StoreError.h"
#include "store/writer/ParquetWriterOptions.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store::details {
    // What a column of a written file holds, as Parquet has it: text (UTF-8 strings), a time
    // (TIMESTAMP in milliseconds, UTC), a whole number (INT64), or a decimal (DECIMAL of 18
    // digits, at one scale for the whole column, stored as INT64).
    //
    // Each is encoded as suits what is recorded: text by a dictionary, as its values repeat (an
    // instrument's id, a side, a kind), so that one the same in every row costs next to
    // nothing; times and whole numbers by their differences (DELTA_BINARY_PACKED), as they
    // count up a little at a time; decimals split by byte (BYTE_STREAM_SPLIT), as prices and
    // sizes share their high bytes from row to row. Then every column is compressed with zstd.
    // Readers of Parquet from 2.11 on read them all, Arrow's from 17.
    enum class ColumnType: std::uint8_t {
        text,
        time,
        integer,
        decimal,
    };

    struct ColumnSpec final {
        std::string name;
        ColumnType type = ColumnType::text;
        bool nullable = false;
    };

    // A Parquet file written a row at a time, the values of each row given column by column,
    // then end_row(): what ParquetWriter's template hands its values to, so that Arrow stays
    // behind it. Rows are kept until ParquetWriterOptions::row_group_rows of them are, then
    // written as one row group.
    //
    // A decimal column's scale is the one the options give it, else the finest precision of the
    // first row group's values in it, else 0 for a column with none: set when the first row
    // group is written, as Parquet's schema comes before the rows. A value of a finer precision
    // than its column's scale cannot be written exactly, and fails the row group it is in.
    class ParquetSink final {
    public:
        // Opens `path` to write `columns`; one already there is replaced.
        [[nodiscard]]
        static std::expected<std::unique_ptr<ParquetSink>, StoreError> create(const std::filesystem::path& path, std::vector<ColumnSpec> columns, ParquetWriterOptions options);

        ParquetSink(const ParquetSink&) = delete;
        ParquetSink& operator=(const ParquetSink&) = delete;
        ~ParquetSink();

        // The current row's value in `column`, of the column's type.
        void text(std::size_t column, std::string_view value);
        void time(std::size_t column, std::chrono::milliseconds value);
        void integer(std::size_t column, std::int64_t value);
        void decimal(std::size_t column, SignedFixedValue raw, FixedPrecision precision);
        // A whole number beyond what the column holds: the row fails at end_row().
        void out_of_range(std::size_t column);
        // None, in a nullable column.
        void null(std::size_t column);

        // Ends the row, writing a row group once it has its rows. Fails when the row group fails
        // to be written: a decimal finer than its column's scale, or the disk.
        [[nodiscard]]
        std::expected<void, StoreError> end_row();

        // Writes the rows kept and the file's footer, and closes it; the file is not readable
        // until then. Once only: nothing is written after.
        [[nodiscard]]
        std::expected<void, StoreError> close();

        [[nodiscard]]
        bool closed() const noexcept;

        // Rows ended so far, written or kept.
        [[nodiscard]]
        std::uint64_t rows() const noexcept;

    private:
        struct State;

        explicit ParquetSink(std::unique_ptr<State> state) noexcept;

        std::unique_ptr<State> _state;
    };
}
