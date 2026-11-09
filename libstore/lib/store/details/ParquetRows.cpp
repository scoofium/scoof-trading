#include "store/details/ParquetRows.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <ratio>
#include <string>
#include <system_error>
#include <utility>

#include <arrow/array.h>
#include <arrow/io/file.h>
#include <arrow/memory_pool.h>
#include <arrow/type.h>
#include <arrow/util/decimal.h>
#include <parquet/arrow/schema.h>

namespace scoof::store::details {
    namespace {
        // A decimal column's value as digits with a point, `scale` of them after it, as Fixed
        // parses: never with an exponent, which Arrow's own formatting uses for small values
        // ("-2.5E-7" for -0.00000025).
        template<typename Decimal, typename Array>
        std::string_view plain_decimal(const arrow::Array& values, const std::int64_t row, std::string& out) {
            const auto& array = static_cast<const Array&>(values);
            std::string digits = Decimal(array.GetValue(row)).ToIntegerString();
            const std::int32_t scale = static_cast<const arrow::DecimalType&>(*array.type()).scale();
            const bool negative = digits.starts_with('-');
            if (negative) {
                digits.erase(0, 1);
            }
            if (scale <= 0) {
                digits.append(static_cast<std::size_t>(-scale), '0');
            } else {
                const auto decimals = static_cast<std::size_t>(scale);
                if (digits.size() <= decimals) {
                    digits.insert(0, decimals - digits.size() + 1, '0');
                }
                digits.insert(digits.size() - decimals, 1, '.');
            }
            out = negative ? "-" + digits : std::move(digits);
            return out;
        }

        // Whether a column of `type` can be read as `kind`: a dictionary's by its values' type.
        bool readable_as(const arrow::DataType& type, const ColumnKind kind) noexcept {
            if (type.id() == arrow::Type::DICTIONARY) {
                return readable_as(*static_cast<const arrow::DictionaryType&>(type).value_type(), kind);
            }
            const bool integer = arrow::is_integer(type.id());
            const bool string = type.id() == arrow::Type::STRING || type.id() == arrow::Type::LARGE_STRING || type.id() == arrow::Type::STRING_VIEW;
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

        // The value at `row` of `array`, where it is stored: in the dictionary, for a dictionary
        // array, which a column is read as when the file's Arrow schema says so, as pandas
        // writes a category column. Nothing for a null.
        std::optional<ParquetRows::Value> value_at(const arrow::Array& array, const std::int64_t row) {
            if (array.IsNull(row)) {
                return std::nullopt;
            }
            if (array.type_id() != arrow::Type::DICTIONARY) {
                return ParquetRows::Value{&array, row};
            }
            const auto& encoded = static_cast<const arrow::DictionaryArray&>(array);
            const arrow::Array& dictionary = *encoded.dictionary();
            const std::int64_t index = encoded.GetValueIndex(row);
            if (dictionary.IsNull(index)) {
                return std::nullopt;
            }
            return ParquetRows::Value{&dictionary, index};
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

        // The scale of a column of `type`, if it is of decimals: a dictionary's by its values'.
        std::optional<std::int32_t> scale_of(const arrow::DataType& type) noexcept {
            if (type.id() == arrow::Type::DICTIONARY) {
                return scale_of(*static_cast<const arrow::DictionaryType&>(type).value_type());
            }
            if (!arrow::is_decimal(type.id())) {
                return std::nullopt;
            }
            return static_cast<const arrow::DecimalType&>(type).scale();
        }

        // The field of `column`, or below zero. Files written before the times were renamed have
        // them under their old names, and hold the same values, so that recordings stay readable.
        [[nodiscard]]
        int field_of(const arrow::Schema& schema, const std::string& column) {
            const int field = schema.GetFieldIndex(column);
            if (field >= 0) {
                return field;
            }
            if (column == "ts_venue") {
                return schema.GetFieldIndex("ts_event");
            }
            if (column == "ts_local") {
                return schema.GetFieldIndex("ts_init");
            }
            return field;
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
        // Every column missing is told before any of the wrong type, as a file of another layout
        // altogether is the likelier mistake.
        std::vector<int> fields;
        for (const auto& column: columns) {
            const int field = field_of(*schema, column);
            if (field < 0) {
                return std::unexpected(StoreError{StoreErrc::missing_column, std::format("no column '{}', or more than one", column)});
            }
            fields.push_back(field);
        }
        // The batch reader selects Parquet's leaf columns, which a nested field has several of,
        // so a field's index in the schema is not its column's: the manifest maps one to the
        // other. Each column is read once, however many fields it serves, and its batch has it
        // once, at its first selection's place.
        const parquet::arrow::SchemaManifest& manifest = (*file)->manifest();
        std::vector<int> leaves;
        std::vector<int> slots;
        std::vector<std::optional<std::int32_t>> scales;
        for (std::size_t i = 0; i < columns.size(); ++i) {
            const arrow::DataType& type = *schema->field(fields[i])->type();
            scales.push_back(scale_of(type));
            const int leaf = manifest.schema_fields[fields[i]].column_index;
            if (leaf < 0 || !readable_as(type, kinds[i])) {
                return std::unexpected(StoreError{StoreErrc::unsupported_column_type, std::format("column '{}' is {}", columns[i], type.ToString())});
            }
            const auto at = std::ranges::find(leaves, leaf);
            slots.push_back(static_cast<int>(at - leaves.begin()));
            if (at == leaves.end()) {
                leaves.push_back(leaf);
            }
        }

        return std::unique_ptr<ParquetRows>(new ParquetRows(std::move(columns), std::move(scales), std::move(slots), std::move(leaves), std::move(*file)));
    }

    ParquetRows::ParquetRows(std::vector<std::string> columns, std::vector<std::optional<std::int32_t>> scales, std::vector<int> slots, std::vector<int> leaves,
                             std::unique_ptr<parquet::arrow::FileReader> file):
        _columns(std::move(columns)),
        _scales(std::move(scales)),
        _slots(std::move(slots)),
        _file(std::move(file)),
        _leaves(std::move(leaves)) {}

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
                if (_next_group >= _file->num_row_groups()) {
                    _batch.reset();
                    return false;
                }
                // A row group at a time: a reader of several is given them all at once, and
                // holds what it was given until it is through, the whole file for one of all.
                auto batches = _file->GetRecordBatchReader({_next_group}, _leaves);
                if (!batches.ok()) {
                    return std::unexpected(StoreError{StoreErrc::read_failed, std::format("row {}: {}", _row, batches.status().ToString())});
                }
                _batches = std::move(*batches);
                ++_next_group;
            }
            auto next = _batches->Next();
            if (!next.ok()) {
                return std::unexpected(StoreError{StoreErrc::read_failed, std::format("row {}: {}", _row, next.status().ToString())});
            }
            _batch = std::move(*next);
            _in_batch = 0;
            if (!_batch) {
                _batches.reset(); // this row group is read: on to the next
            }
        }
        return true;
    }

    bool ParquetRows::is_null(const std::size_t column) const {
        return !value_at(*_batch->column(_slots[column]), _in_batch);
    }

    StoreError ParquetRows::error_at(const std::size_t column, const StoreErrc errc, const std::string_view what) const {
        return StoreError{errc, std::format("column '{}', row {}: {}", _columns[column], _row, what)};
    }

    std::expected<ParquetRows::Value, StoreError> ParquetRows::value_of(const std::size_t column) const {
        const auto value = value_at(*_batch->column(_slots[column]), _in_batch);
        if (!value) {
            return std::unexpected(error_at(column, StoreErrc::null_value, "null"));
        }
        return *value;
    }

    std::expected<std::chrono::milliseconds, StoreError> ParquetRows::time(const std::size_t column, const TimeUnit integer_unit) const {
        const auto value = value_of(column);
        if (!value) {
            return std::unexpected(value.error());
        }
        const auto [array, row] = *value;
        if (array->type_id() == arrow::Type::TIMESTAMP) {
            const auto& timestamps = static_cast<const arrow::TimestampArray&>(*array);
            return to_millis(timestamps.Value(row), unit_of(static_cast<const arrow::TimestampType&>(*timestamps.type())));
        }
        const auto count = integer_at(*array, row);
        if (!count) {
            return std::unexpected(error_at(column, StoreErrc::invalid_value, "beyond a timestamp's range"));
        }
        return to_millis(*count, integer_unit);
    }

    std::expected<std::string_view, StoreError> ParquetRows::decimal_text(const std::size_t column) const {
        const auto value = value_of(column);
        if (!value) {
            return std::unexpected(value.error());
        }
        const arrow::Array& values = *value->array;
        const std::int64_t row = value->index;
        switch (values.type_id()) {
            case arrow::Type::DOUBLE:
            case arrow::Type::FLOAT: {
                const double number = values.type_id() == arrow::Type::DOUBLE ? static_cast<const arrow::DoubleArray&>(values).Value(row)
                                                                                : static_cast<const arrow::FloatArray&>(values).Value(row);
                if (!std::isfinite(number)) {
                    return std::unexpected(error_at(column, StoreErrc::invalid_value, "not a finite number"));
                }
                if (values.type_id() == arrow::Type::FLOAT) {
                    return shortest(static_cast<float>(number), _scratch);
                }
                return shortest(number, _scratch);
            }
            case arrow::Type::DECIMAL32:
                return plain_decimal<arrow::Decimal32, arrow::Decimal32Array>(values, row, _scratch);
            case arrow::Type::DECIMAL64:
                return plain_decimal<arrow::Decimal64, arrow::Decimal64Array>(values, row, _scratch);
            case arrow::Type::DECIMAL128:
                return plain_decimal<arrow::Decimal128, arrow::Decimal128Array>(values, row, _scratch);
            case arrow::Type::DECIMAL256:
                return plain_decimal<arrow::Decimal256, arrow::Decimal256Array>(values, row, _scratch);
            default:
                return text(column);
        }
    }

    std::expected<std::string_view, StoreError> ParquetRows::text(const std::size_t column) const {
        const auto value = value_of(column);
        if (!value) {
            return std::unexpected(value.error());
        }
        const arrow::Array& values = *value->array;
        const std::int64_t row = value->index;
        switch (values.type_id()) {
            case arrow::Type::STRING:
                return static_cast<const arrow::StringArray&>(values).GetView(row);
            case arrow::Type::LARGE_STRING:
                return static_cast<const arrow::LargeStringArray&>(values).GetView(row);
            case arrow::Type::STRING_VIEW:
                return static_cast<const arrow::StringViewArray&>(values).GetView(row);
            case arrow::Type::UINT64:
                // Its values beyond an int64 are still ids.
                _scratch = std::to_string(static_cast<const arrow::UInt64Array&>(values).Value(row));
                return _scratch;
            default:
                if (const auto integer = integer_at(values, row)) {
                    return digits(*integer, _scratch);
                }
                return std::unexpected(error_at(column, StoreErrc::unsupported_column_type, values.type()->ToString()));
        }
    }

    std::expected<bool, StoreError> ParquetRows::flag(const std::size_t column) const {
        const auto value = value_of(column);
        if (!value) {
            return std::unexpected(value.error());
        }
        return static_cast<const arrow::BooleanArray&>(*value->array).Value(value->index);
    }
}
