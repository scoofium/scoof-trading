#pragma once

// Writes the Parquet files the readers' tests read, with Arrow's writer: columns of any type,
// with nulls, in row groups of any size.

#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <arrow/api.h>
#include <arrow/io/file.h>
#include <parquet/arrow/writer.h>

namespace scoof::store::test {
    inline void check(const arrow::Status& status) {
        if (!status.ok()) {
            throw std::runtime_error(status.ToString());
        }
    }

    template<typename T>
    T check(arrow::Result<T> result) {
        check(result.status());
        return std::move(*result);
    }

    struct Column final {
        std::string name;
        std::shared_ptr<arrow::Array> values;
    };

    template<typename Builder, typename T>
    std::shared_ptr<arrow::Array> build(Builder& builder, const std::vector<std::optional<T>>& values) {
        for (const auto& value: values) {
            check(value ? builder.Append(*value) : builder.AppendNull());
        }
        return check(builder.Finish());
    }

    inline std::shared_ptr<arrow::Array> int64s(const std::vector<std::optional<std::int64_t>>& values) {
        arrow::Int64Builder builder;
        return build(builder, values);
    }

    inline std::shared_ptr<arrow::Array> doubles(const std::vector<std::optional<double>>& values) {
        arrow::DoubleBuilder builder;
        return build(builder, values);
    }

    inline std::shared_ptr<arrow::Array> strings(const std::vector<std::optional<std::string>>& values) {
        arrow::StringBuilder builder;
        return build(builder, values);
    }

    inline std::shared_ptr<arrow::Array> bools(const std::vector<std::optional<bool>>& values) {
        arrow::BooleanBuilder builder;
        return build(builder, values);
    }

    inline std::shared_ptr<arrow::Array> timestamps(const arrow::TimeUnit::type unit, const std::vector<std::optional<std::int64_t>>& values) {
        arrow::TimestampBuilder builder(arrow::timestamp(unit), arrow::default_memory_pool());
        return build(builder, values);
    }

    // Strings stored as a dictionary of the distinct ones, as pandas writes a category column.
    inline std::shared_ptr<arrow::Array> dictionary_strings(const std::vector<std::optional<std::string>>& values) {
        arrow::StringDictionaryBuilder builder;
        return build(builder, values);
    }

    inline std::shared_ptr<arrow::Array> string_views(const std::vector<std::optional<std::string>>& values) {
        arrow::StringViewBuilder builder;
        return build(builder, values);
    }

    // A struct of one int64 field, "x", for a nested column the readers have no use for.
    inline std::shared_ptr<arrow::Array> structs(const std::vector<std::optional<std::int64_t>>& values) {
        const auto x = int64s(values);
        return check(arrow::StructArray::Make({x}, std::vector<std::string>{"x"}));
    }

    // Decimals of `scale` digits after the point, from their text.
    inline std::shared_ptr<arrow::Array> decimals(const std::int32_t precision, const std::int32_t scale, const std::vector<std::optional<std::string>>& values) {
        arrow::Decimal128Builder builder(arrow::decimal128(precision, scale), arrow::default_memory_pool());
        for (const auto& value: values) {
            if (!value) {
                check(builder.AppendNull());
                continue;
            }
            arrow::Decimal128 decimal;
            std::int32_t digits = 0;
            std::int32_t text_scale = 0;
            check(arrow::Decimal128::FromString(*value, &decimal, &digits, &text_scale));
            check(builder.Append(check(decimal.Rescale(text_scale, scale))));
        }
        return check(builder.Finish());
    }

    // A file name in the temporary directory no other run of the test will use at once.
    inline std::filesystem::path temp_path(const std::string_view stem) {
        return std::filesystem::temp_directory_path() / std::format("{}_{:08x}.parquet", stem, std::random_device{}());
    }

    // Writes `columns`, all as long, to `path`, in row groups of `row_group_rows`.
    inline void write_parquet(const std::filesystem::path& path, const std::vector<Column>& columns, const std::int64_t row_group_rows = 1 << 20) {
        arrow::FieldVector fields;
        arrow::ArrayVector arrays;
        for (const auto& [name, values]: columns) {
            fields.push_back(arrow::field(name, values->type()));
            arrays.push_back(values);
        }
        const auto table = arrow::Table::Make(arrow::schema(fields), arrays);
        const auto out = check(arrow::io::FileOutputStream::Open(path.string()));
        // With the Arrow schema stored, as pyarrow and pandas write it, so that dictionaries and
        // views are read back as such rather than as plain strings.
        const auto arrow_properties = parquet::ArrowWriterProperties::Builder().store_schema()->build();
        check(parquet::arrow::WriteTable(*table, arrow::default_memory_pool(), out, row_group_rows, parquet::default_writer_properties(), arrow_properties));
        check(out->Close());
    }
}
