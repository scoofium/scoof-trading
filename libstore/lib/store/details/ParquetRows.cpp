#include "store/details/ParquetRows.h"

#include <charconv>
#include <cmath>
#include <format>
#include <numeric>
#include <ratio>
#include <system_error>
#include <utility>

#include <arrow/array.h>
#include <arrow/io/file.h>
#include <arrow/memory_pool.h>
#include <arrow/type.h>

namespace scoof::store::details {
    namespace {
        // Whether a column of `type` can be read as `kind`.
        bool readable_as(const arrow::DataType& type, const ColumnKind kind) noexcept {
            const bool integer = arrow::is_integer(type.id());
            const bool string = type.id() == arrow::Type::STRING || type.id() == arrow::Type::LARGE_STRING;
            switch (kind) {
                case ColumnKind::time:
                    return integer || type.id() == arrow::Type::TIMESTAMP;
                case ColumnKind::decimal:
                    return integer || string || arrow::is_decimal(type.id()) || type.id() == arrow::Type::FLOAT || type.id() == arrow::Type::DOUBLE;
                case ColumnKind::text:
                    return integer || string;
                case ColumnKind::flag:
                    return type.id() == arrow::Type::BOOL;
            }
            return false;
        }

        template<typename Rep, typename Period>
        std::chrono::milliseconds to_millis(const std::int64_t count) noexcept {
            return std::chrono::floor<std::chrono::milliseconds>(std::chrono::duration<Rep, Period>(count));
        }

        std::chrono::milliseconds to_millis(const std::int64_t count, const TimeUnit unit) noexcept {
            switch (unit) {
                case TimeUnit::seconds:
                    return to_millis<std::int64_t, std::ratio<1>>(count);
                case TimeUnit::milliseconds:
                    return std::chrono::milliseconds(count);
                case TimeUnit::microseconds:
                    return to_millis<std::int64_t, std::micro>(count);
                case TimeUnit::nanoseconds:
                    return to_millis<std::int64_t, std::nano>(count);
            }
            return std::chrono::milliseconds(count);
        }

        TimeUnit unit_of(const arrow::TimestampType& type) noexcept {
            switch (type.unit()) {
                case arrow::TimeUnit::SECOND:
                    return TimeUnit::seconds;
                case arrow::TimeUnit::MILLI:
                    return TimeUnit::milliseconds;
                case arrow::TimeUnit::MICRO:
                    return TimeUnit::microseconds;
                case arrow::TimeUnit::NANO:
                    return TimeUnit::nanoseconds;
            }
            return TimeUnit::milliseconds;
        }

        // The integer at `row` of an array of any integer type, if it fits in an int64.
        std::optional<std::int64_t> integer_at(const arrow::Array& array, const std::int64_t row) noexcept {
            switch (array.type_id()) {
                case arrow::Type::INT8:
                    return static_cast<const arrow::Int8Array&>(array).Value(row);
                case arrow::Type::INT16:
                    return static_cast<const arrow::Int16Array&>(array).Value(row);
                case arrow::Type::INT32:
                    return static_cast<const arrow::Int32Array&>(array).Value(row);
                case arrow::Type::INT64:
                    return static_cast<const arrow::Int64Array&>(array).Value(row);
                case arrow::Type::UINT8:
                    return static_cast<const arrow::UInt8Array&>(array).Value(row);
                case arrow::Type::UINT16:
                    return static_cast<const arrow::UInt16Array&>(array).Value(row);
                case arrow::Type::UINT32:
                    return static_cast<const arrow::UInt32Array&>(array).Value(row);
                case arrow::Type::UINT64: {
                    const std::uint64_t value = static_cast<const arrow::UInt64Array&>(array).Value(row);
                    if (!std::in_range<std::int64_t>(value)) {
                        return std::nullopt;
                    }
                    return static_cast<std::int64_t>(value);
                }
                default:
                    return std::nullopt;
            }
        }

        // The shortest text that reads back as `value`: what the writer of a double meant.
        template<std::floating_point F>
        std::string_view shortest(const F value, std::string& out) {
            out.resize(64);
            const auto [end, ec] = std::to_chars(out.data(), out.data() + out.size(), value, std::chars_format::fixed);
            out.resize(ec == std::errc{} ? static_cast<std::size_t>(end - out.data()) : 0);
            return out;
        }

        std::string_view digits(const std::int64_t value, std::string& out) {
            out.resize(24);
            const auto [end, ec] = std::to_chars(out.data(), out.data() + out.size(), value);
            out.resize(static_cast<std::size_t>(end - out.data()));
            return out;
        }
    }

    std::expected<std::unique_ptr<ParquetRows>, StoreError> ParquetRows::open(const std::filesystem::path& path, std::vector<std::string> columns, const std::vector<ColumnKind>& kinds) {
        auto input = arrow::io::ReadableFile::Open(path.string());
        if (!input.ok()) {
            return std::unexpected(StoreError{StoreErrc::open_failed, input.status().ToString()});
        }
        auto file = parquet::arrow::OpenFile(*input, arrow::default_memory_pool());
        if (!file.ok()) {
            return std::unexpected(StoreError{StoreErrc::open_failed, file.status().ToString()});
        }

        std::shared_ptr<arrow::Schema> schema;
        if (const auto status = (*file)->GetSchema(&schema); !status.ok()) {
            return std::unexpected(StoreError{StoreErrc::open_failed, status.ToString()});
        }
        // In a schema of top-level primitive columns only, the one this reader takes, a field's
        // index is its Parquet column's too, which the batch reader selects by.
        // Every column missing is told before any of the wrong type, as a file of another layout
        // altogether is the likelier mistake.
        std::vector<int> indices;
        for (const auto& column: columns) {
            const int index = schema->GetFieldIndex(column);
            if (index < 0) {
                return std::unexpected(StoreError{StoreErrc::missing_column, std::format("no column '{}', or more than one", column)});
            }
            indices.push_back(index);
        }
        for (std::size_t i = 0; i < columns.size(); ++i) {
            const arrow::DataType& type = *schema->field(indices[i])->type();
            if (type.num_fields() > 0 || !readable_as(type, kinds[i])) {
                return std::unexpected(StoreError{StoreErrc::unsupported_column_type, std::format("column '{}' is {}", columns[i], type.ToString())});
            }
        }
        for (int i = 0; i < schema->num_fields(); ++i) {
            if (schema->field(i)->type()->num_fields() > 0) {
                // A nested column has several Parquet columns, which would shift the indices.
                return std::unexpected(StoreError{StoreErrc::unsupported_column_type, std::format("column '{}' is nested", schema->field(i)->name())});
            }
        }

        std::vector<int> row_groups((*file)->num_row_groups());
        std::iota(row_groups.begin(), row_groups.end(), 0);
        auto batches = (*file)->GetRecordBatchReader(row_groups, indices);
        if (!batches.ok()) {
            return std::unexpected(StoreError{StoreErrc::open_failed, batches.status().ToString()});
        }
        return std::unique_ptr<ParquetRows>(new ParquetRows(std::move(columns), std::move(*file), std::move(*batches)));
    }

    ParquetRows::ParquetRows(std::vector<std::string> columns, std::unique_ptr<parquet::arrow::FileReader> file, std::unique_ptr<arrow::RecordBatchReader> batches):
        _columns(std::move(columns)),
        _file(std::move(file)),
        _batches(std::move(batches)) {}

    ParquetRows::~ParquetRows() = default;

    std::expected<bool, StoreError> ParquetRows::advance() {
        if (_started) {
            ++_row;
        }
        _started = true;
        ++_in_batch;
        // Batches may be empty, so read on until one has rows or none is left.
        while (!_batch || _in_batch >= _batch->num_rows()) {
            if (!_batches) {
                return false;
            }
            auto next = _batches->Next();
            if (!next.ok()) {
                return std::unexpected(StoreError{StoreErrc::read_failed, std::format("row {}: {}", _row, next.status().ToString())});
            }
            _batch = std::move(*next);
            _in_batch = 0;
            if (!_batch) {
                _batches.reset();
                return false;
            }
        }
        return true;
    }

    bool ParquetRows::is_null(const std::size_t column) const {
        return _batch->column(static_cast<int>(column))->IsNull(_in_batch);
    }

    StoreError ParquetRows::error_at(const std::size_t column, const StoreErrc errc, const std::string_view what) const {
        return StoreError{errc, std::format("column '{}', row {}: {}", _columns[column], _row, what)};
    }

    std::expected<const arrow::Array*, StoreError> ParquetRows::value_of(const std::size_t column) const {
        const arrow::Array* array = _batch->column(static_cast<int>(column)).get();
        if (array->IsNull(_in_batch)) {
            return std::unexpected(error_at(column, StoreErrc::null_value, "null"));
        }
        return array;
    }

    std::expected<std::chrono::milliseconds, StoreError> ParquetRows::time(const std::size_t column, const TimeUnit integer_unit) const {
        const auto array = value_of(column);
        if (!array) {
            return std::unexpected(array.error());
        }
        if ((*array)->type_id() == arrow::Type::TIMESTAMP) {
            const auto& timestamps = static_cast<const arrow::TimestampArray&>(**array);
            return to_millis(timestamps.Value(_in_batch), unit_of(static_cast<const arrow::TimestampType&>(*timestamps.type())));
        }
        const auto count = integer_at(**array, _in_batch);
        if (!count) {
            return std::unexpected(error_at(column, StoreErrc::invalid_value, "beyond a timestamp's range"));
        }
        return to_millis(*count, integer_unit);
    }

    std::expected<std::string_view, StoreError> ParquetRows::decimal_text(const std::size_t column) const {
        const auto array = value_of(column);
        if (!array) {
            return std::unexpected(array.error());
        }
        const arrow::Array& values = **array;
        switch (values.type_id()) {
            case arrow::Type::DOUBLE:
            case arrow::Type::FLOAT: {
                const double value = values.type_id() == arrow::Type::DOUBLE ? static_cast<const arrow::DoubleArray&>(values).Value(_in_batch)
                                                                               : static_cast<const arrow::FloatArray&>(values).Value(_in_batch);
                if (!std::isfinite(value)) {
                    return std::unexpected(error_at(column, StoreErrc::invalid_value, "not a finite number"));
                }
                if (values.type_id() == arrow::Type::FLOAT) {
                    return shortest(static_cast<float>(value), _scratch);
                }
                return shortest(value, _scratch);
            }
            case arrow::Type::DECIMAL32:
                _scratch = static_cast<const arrow::Decimal32Array&>(values).FormatValue(_in_batch);
                return _scratch;
            case arrow::Type::DECIMAL64:
                _scratch = static_cast<const arrow::Decimal64Array&>(values).FormatValue(_in_batch);
                return _scratch;
            case arrow::Type::DECIMAL128:
                _scratch = static_cast<const arrow::Decimal128Array&>(values).FormatValue(_in_batch);
                return _scratch;
            case arrow::Type::DECIMAL256:
                _scratch = static_cast<const arrow::Decimal256Array&>(values).FormatValue(_in_batch);
                return _scratch;
            default:
                return text(column);
        }
    }

    std::expected<std::string_view, StoreError> ParquetRows::text(const std::size_t column) const {
        const auto array = value_of(column);
        if (!array) {
            return std::unexpected(array.error());
        }
        const arrow::Array& values = **array;
        switch (values.type_id()) {
            case arrow::Type::STRING:
                return static_cast<const arrow::StringArray&>(values).GetView(_in_batch);
            case arrow::Type::LARGE_STRING:
                return static_cast<const arrow::LargeStringArray&>(values).GetView(_in_batch);
            case arrow::Type::UINT64:
                // Its values beyond an int64 are still ids.
                _scratch = std::to_string(static_cast<const arrow::UInt64Array&>(values).Value(_in_batch));
                return _scratch;
            default:
                if (const auto value = integer_at(values, _in_batch)) {
                    return digits(*value, _scratch);
                }
                return std::unexpected(error_at(column, StoreErrc::unsupported_column_type, values.type()->ToString()));
        }
    }

    std::expected<bool, StoreError> ParquetRows::flag(const std::size_t column) const {
        const auto array = value_of(column);
        if (!array) {
            return std::unexpected(array.error());
        }
        return static_cast<const arrow::BooleanArray&>(**array).Value(_in_batch);
    }
}
