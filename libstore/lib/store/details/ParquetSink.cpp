#include "store/details/ParquetSink.h"

#include <algorithm>
#include <format>
#include <limits>
#include <optional>
#include <utility>

#include <arrow/api.h>
#include <arrow/io/file.h>
#include <arrow/util/decimal.h>
#include <parquet/arrow/writer.h>
#include <parquet/properties.h>

namespace scoof::store::details {
    namespace {
        // The digits of a decimal column: those an int64, and so a Fixed, always holds, which
        // Parquet stores as an INT64 too.
        constexpr std::int32_t DECIMAL_DIGITS = 18;
        constexpr std::int64_t DECIMAL_LIMIT = 999'999'999'999'999'999; // 18 nines

        // A decimal value as given: its raw units at its own precision.
        struct Decimal final {
            SignedFixedValue raw;
            FixedPrecision precision;
        };

        StoreError failure(const StoreErrc errc, std::string detail) {
            return StoreError{.errc = errc, .detail = std::move(detail)};
        }

        StoreError failure(const StoreErrc errc, const arrow::Status& status) {
            return failure(errc, status.ToString());
        }

        std::shared_ptr<arrow::DataType> time_type() {
            return arrow::timestamp(arrow::TimeUnit::MILLI, "UTC");
        }

        // `raw` at `precision` as raw units at `scale`, no coarser; nothing when it does not fit
        // the column's digits.
        [[nodiscard]]
        std::optional<std::int64_t> rescaled(const Decimal value, const FixedPrecision scale) {
            std::int64_t raw = value.raw;
            for (FixedPrecision p = value.precision; p < scale; ++p) {
                if (raw > DECIMAL_LIMIT / 10 || raw < -DECIMAL_LIMIT / 10) {
                    return std::nullopt;
                }
                raw *= 10;
            }
            if (raw > DECIMAL_LIMIT || raw < -DECIMAL_LIMIT) {
                return std::nullopt;
            }
            return raw;
        }
    }

    // One column's values of the rows kept: in an Arrow builder for text and times, and as given
    // for decimals, whose scale may not be known before the first row group is written.
    struct Column final {
        ColumnSpec spec;
        std::unique_ptr<arrow::ArrayBuilder> builder; // text and times
        std::vector<std::optional<Decimal>> decimals;
        FixedPrecision scale = 0;           // a decimal column's, once the schema is set
        std::optional<FixedPrecision> given; // by the options
        bool filled = false;                 // has the current row's value
    };

    struct ParquetSink::State final {
        std::filesystem::path path;
        ParquetWriterOptions options;
        std::vector<Column> columns;
        std::shared_ptr<arrow::io::FileOutputStream> out;
        std::shared_ptr<arrow::Schema> schema;            // once the first row group is written
        std::unique_ptr<parquet::arrow::FileWriter> writer; // likewise
        std::uint64_t rows = 0;    // ended
        std::uint64_t written = 0; // of them, in row groups written
        std::size_t kept = 0;      // of them, not yet
        bool closed = false;
        std::optional<StoreError> error; // of a builder taking a value, told at the row's end

        void check(const arrow::Status& status) {
            if (!status.ok() && !error) {
                error = failure(StoreErrc::write_failed, status);
            }
        }

        // Sets each decimal column's scale and the schema, from the rows kept.
        [[nodiscard]]
        std::expected<void, StoreError> start() {
            arrow::FieldVector fields;
            for (Column& column: columns) {
                std::shared_ptr<arrow::DataType> type;
                switch (column.spec.type) {
                    case ColumnType::text:
                        type = arrow::utf8();
                        break;
                    case ColumnType::time:
                        type = time_type();
                        break;
                    case ColumnType::integer:
                        type = arrow::int64();
                        break;
                    case ColumnType::decimal: {
                        FixedPrecision finest = 0;
                        for (const auto& value: column.decimals) {
                            if (value) {
                                finest = std::max(finest, value->precision);
                            }
                        }
                        column.scale = column.given.value_or(finest);
                        if (column.scale > DECIMAL_DIGITS) {
                            return std::unexpected(failure(StoreErrc::invalid_value, std::format("{}: a scale of {} is more digits than a column has, {}", column.spec.name, column.scale, DECIMAL_DIGITS)));
                        }
                        type = arrow::decimal128(DECIMAL_DIGITS, column.scale);
                        break;
                    }
                }
                fields.push_back(arrow::field(column.spec.name, std::move(type), column.spec.nullable));
            }
            // The file's own metadata, which Arrow's writer keeps in the footer of Parquet's.
            std::shared_ptr<arrow::KeyValueMetadata> metadata;
            if (!options.metadata.empty()) {
                metadata = std::make_shared<arrow::KeyValueMetadata>();
                for (const auto& [key, value]: options.metadata) {
                    metadata->Append(key, value);
                }
            }
            schema = arrow::schema(std::move(fields), std::move(metadata));

            // See ColumnType for why each is encoded as it is, as measured on recordings of a
            // book: a third smaller than with the defaults. Decimals of 18 digits fit an INT64,
            // which BYTE_STREAM_SPLIT can split by byte, so that zstd finds the high bytes the
            // same from row to row; deltas do worse, as a book's rows go from level to level.
            parquet::WriterProperties::Builder properties;
            properties.compression(parquet::Compression::ZSTD);
            properties.enable_store_decimal_as_integer();
            for (const Column& column: columns) {
                switch (column.spec.type) {
                    case ColumnType::time:
                    case ColumnType::integer:
                        properties.disable_dictionary(column.spec.name);
                        properties.encoding(column.spec.name, parquet::Encoding::DELTA_BINARY_PACKED);
                        break;
                    case ColumnType::decimal:
                        properties.disable_dictionary(column.spec.name);
                        properties.encoding(column.spec.name, parquet::Encoding::BYTE_STREAM_SPLIT);
                        break;
                    case ColumnType::text:
                        break; // by a dictionary, as by default
                }
            }
            auto opened = parquet::arrow::FileWriter::Open(*schema, arrow::default_memory_pool(), out, properties.build(),
                                                           parquet::ArrowWriterProperties::Builder().store_schema()->build());
            if (!opened.ok()) {
                return std::unexpected(failure(StoreErrc::write_failed, opened.status()));
            }
            writer = std::move(*opened);
            return {};
        }

        // Writes the rows kept as a row group.
        [[nodiscard]]
        std::expected<void, StoreError> flush() {
            if (!writer) {
                if (auto started = start(); !started) {
                    return started;
                }
            }
            if (kept == 0) {
                return {};
            }
            arrow::ArrayVector arrays;
            for (Column& column: columns) {
                std::shared_ptr<arrow::Array> array;
                if (column.spec.type == ColumnType::decimal) {
                    arrow::Decimal128Builder builder(arrow::decimal128(DECIMAL_DIGITS, column.scale));
                    for (std::size_t i = 0; i < column.decimals.size(); ++i) {
                        const auto& value = column.decimals[i];
                        if (!value) {
                            if (const auto status = builder.AppendNull(); !status.ok()) {
                                return std::unexpected(failure(StoreErrc::write_failed, status));
                            }
                            continue;
                        }
                        const std::uint64_t row = written + i;
                        if (value->precision > column.scale) {
                            return std::unexpected(failure(StoreErrc::invalid_value, std::format("{}, row {}: {} decimals, finer than the column's {}; give its scale in the options",
                                                                                                column.spec.name, row, value->precision, column.scale)));
                        }
                        const auto raw = rescaled(*value, column.scale);
                        if (!raw) {
                            return std::unexpected(failure(StoreErrc::invalid_value, std::format("{}, row {}: more than {} digits at the column's scale", column.spec.name, row, DECIMAL_DIGITS)));
                        }
                        if (const auto status = builder.Append(arrow::Decimal128(*raw)); !status.ok()) {
                            return std::unexpected(failure(StoreErrc::write_failed, status));
                        }
                    }
                    column.decimals.clear();
                    const auto status = builder.Finish(&array);
                    if (!status.ok()) {
                        return std::unexpected(failure(StoreErrc::write_failed, status));
                    }
                } else if (const auto status = column.builder->Finish(&array); !status.ok()) {
                    return std::unexpected(failure(StoreErrc::write_failed, status));
                }
                arrays.push_back(std::move(array));
            }
            const auto table = arrow::Table::Make(schema, std::move(arrays), static_cast<std::int64_t>(kept));
            if (const auto status = writer->WriteTable(*table, static_cast<std::int64_t>(kept)); !status.ok()) {
                return std::unexpected(failure(StoreErrc::write_failed, status));
            }
            written += kept;
            kept = 0;
            return {};
        }
    };

    ParquetSink::ParquetSink(std::unique_ptr<State> state) noexcept:
        _state(std::move(state)) {}

    ParquetSink::~ParquetSink() = default;

    std::expected<std::unique_ptr<ParquetSink>, StoreError> ParquetSink::create(const std::filesystem::path& path, std::vector<ColumnSpec> columns, ParquetWriterOptions options) {
        if (options.row_group_rows == 0) {
            return std::unexpected(failure(StoreErrc::invalid_value, "a row group of no rows"));
        }
        auto out = arrow::io::FileOutputStream::Open(path.string());
        if (!out.ok()) {
            return std::unexpected(failure(StoreErrc::open_failed, out.status()));
        }
        auto state = std::make_unique<State>();
        state->path = path;
        state->out = std::move(*out);
        for (ColumnSpec& spec: columns) {
            Column column;
            column.spec = std::move(spec);
            switch (column.spec.type) {
                case ColumnType::text:
                    column.builder = std::make_unique<arrow::StringBuilder>();
                    break;
                case ColumnType::time:
                    column.builder = std::make_unique<arrow::TimestampBuilder>(time_type(), arrow::default_memory_pool());
                    break;
                case ColumnType::integer:
                    column.builder = std::make_unique<arrow::Int64Builder>();
                    break;
                case ColumnType::decimal:
                    if (const auto given = options.scales.find(column.spec.name); given != options.scales.end()) {
                        column.given = given->second;
                    }
                    break;
            }
            state->columns.push_back(std::move(column));
        }
        state->options = std::move(options);
        return std::unique_ptr<ParquetSink>(new ParquetSink(std::move(state)));
    }

    // A builder fails only as memory runs out; it is told at the end of the row.
    void ParquetSink::text(const std::size_t column, const std::string_view value) {
        Column& at = _state->columns[column];
        at.filled = true;
        _state->check(static_cast<arrow::StringBuilder&>(*at.builder).Append(value));
    }

    void ParquetSink::time(const std::size_t column, const std::chrono::milliseconds value) {
        Column& at = _state->columns[column];
        at.filled = true;
        _state->check(static_cast<arrow::TimestampBuilder&>(*at.builder).Append(value.count()));
    }

    void ParquetSink::integer(const std::size_t column, const std::int64_t value) {
        Column& at = _state->columns[column];
        at.filled = true;
        _state->check(static_cast<arrow::Int64Builder&>(*at.builder).Append(value));
    }

    void ParquetSink::out_of_range(const std::size_t column) {
        Column& at = _state->columns[column];
        at.filled = true;
        if (!_state->error) {
            _state->error = failure(StoreErrc::invalid_value, std::format("{}, row {}: beyond what an INT64 holds", at.spec.name, _state->rows));
        }
    }

    void ParquetSink::decimal(const std::size_t column, const SignedFixedValue raw, const FixedPrecision precision) {
        Column& at = _state->columns[column];
        at.filled = true;
        at.decimals.push_back(Decimal{.raw = raw, .precision = precision});
    }

    void ParquetSink::null(const std::size_t column) {
        Column& at = _state->columns[column];
        at.filled = true;
        if (at.spec.type == ColumnType::decimal) {
            at.decimals.emplace_back(std::nullopt);
        } else {
            _state->check(at.builder->AppendNull());
        }
    }

    std::expected<void, StoreError> ParquetSink::end_row() {
        State& state = *_state;
        if (state.closed) {
            return std::unexpected(failure(StoreErrc::write_failed, "the file is closed"));
        }
        if (state.error) {
            return std::unexpected(*state.error);
        }
        for (Column& column: state.columns) {
            if (!column.filled) {
                return std::unexpected(failure(StoreErrc::write_failed, std::format("{}: no value in row {}", column.spec.name, state.rows)));
            }
            column.filled = false;
        }
        state.rows += 1;
        state.kept += 1;
        if (state.kept < state.options.row_group_rows) {
            return {};
        }
        return state.flush();
    }

    std::expected<void, StoreError> ParquetSink::close() {
        State& state = *_state;
        if (state.closed) {
            return {};
        }
        state.closed = true;
        if (auto flushed = state.flush(); !flushed) {
            static_cast<void>(state.out->Close()); // the error is the flush's
            return flushed;
        }
        if (const auto status = state.writer->Close(); !status.ok()) {
            return std::unexpected(failure(StoreErrc::write_failed, status));
        }
        if (const auto status = state.out->Close(); !status.ok()) {
            return std::unexpected(failure(StoreErrc::write_failed, status));
        }
        return {};
    }

    bool ParquetSink::closed() const noexcept {
        return _state->closed;
    }

    std::uint64_t ParquetSink::rows() const noexcept {
        return _state->rows;
    }
}
