#include "store/csv/CsvDump.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <arrow/array.h>
#include <arrow/io/file.h>
#include <arrow/memory_pool.h>
#include <arrow/record_batch.h>
#include <arrow/scalar.h>
#include <arrow/type.h>
#include <parquet/arrow/reader.h>
#include <parquet/arrow/schema.h>

#include "store/StoreErrc.h"
#include "store/details/ArrowDecimal.h"

namespace scoof::store {
    namespace {
        // A file open to be dumped: its columns, as named, and the leaf columns of Parquet's
        // that hold them, each once, which its batch reader is given.
        struct DumpFile final {
            std::unique_ptr<parquet::arrow::FileReader> reader;
            std::vector<std::shared_ptr<arrow::Field>> fields{};
            std::vector<int> leaves{};
        };

        StoreError error_of(const std::filesystem::path& path, const StoreErrc errc, const std::string_view what) {
            return StoreError{errc, std::format("{}: {}", path.string(), what)};
        }

        // The file at `path`, of the columns `names` names, or every one of its own where none.
        [[nodiscard]]
        std::expected<DumpFile, StoreError> open(const std::filesystem::path& path, const std::vector<std::string>& names) {
            auto input = arrow::io::ReadableFile::Open(path.string());
            if (!input.ok()) {
                return std::unexpected(error_of(path, StoreErrc::open_failed, input.status().ToString()));
            }
            auto reader = parquet::arrow::OpenFile(*input, arrow::default_memory_pool());
            if (!reader.ok()) {
                return std::unexpected(error_of(path, StoreErrc::open_failed, reader.status().ToString()));
            }
            std::shared_ptr<arrow::Schema> schema;
            if (const auto status = (*reader)->GetSchema(&schema); !status.ok()) {
                return std::unexpected(error_of(path, StoreErrc::open_failed, status.ToString()));
            }
            DumpFile file{.reader = std::move(*reader)};
            std::vector<int> indices;
            if (names.empty()) {
                for (int i = 0; i < schema->num_fields(); ++i) {
                    indices.push_back(i);
                }
            } else {
                for (const std::string& name: names) {
                    const int index = schema->GetFieldIndex(name);
                    if (index < 0) {
                        return std::unexpected(error_of(path, StoreErrc::missing_column, std::format("no column '{}', or more than one", name)));
                    }
                    indices.push_back(index);
                }
            }
            const parquet::arrow::SchemaManifest& manifest = file.reader->manifest();
            for (const int index: indices) {
                const auto& field = schema->field(index);
                const int leaf = manifest.schema_fields[static_cast<std::size_t>(index)].column_index;
                if (leaf < 0 || arrow::is_nested(field->type()->id())) {
                    return std::unexpected(error_of(path, StoreErrc::unsupported_column_type, std::format("column '{}' is {}, which no line can hold", field->name(), field->type()->ToString())));
                }
                file.fields.push_back(field);
                if (!std::ranges::contains(file.leaves, leaf)) {
                    file.leaves.push_back(leaf);
                }
            }
            return file;
        }

        using Fields = std::vector<std::shared_ptr<arrow::Field>>;

        // Whether `file` has the columns `first` had, by name and type, in their order.
        [[nodiscard]]
        std::expected<void, StoreError> same_columns(const std::filesystem::path& path, const DumpFile& file, const Fields& first, const bool every_column) {
            const auto describe = [](const Fields& of) {
                std::string out;
                for (const auto& field: of) {
                    std::format_to(std::back_inserter(out), "{}{} {}", out.empty() ? "" : ", ", field->name(), field->type()->ToString());
                }
                return out;
            };
            bool same = file.fields.size() == first.size();
            for (std::size_t i = 0; same && i < first.size(); ++i) {
                same = file.fields[i]->name() == first[i]->name() && file.fields[i]->type()->Equals(*first[i]->type());
            }
            if (!same) {
                return std::unexpected(error_of(path, StoreErrc::columns_differ, std::format("{}{}, not those of the first file, {}", every_column ? "its columns are " : "", describe(file.fields), describe(first))));
            }
            return {};
        }

        void append_quoted(std::string& line, const std::string_view text) {
            if (text.find_first_of(",\"\r\n") == std::string_view::npos) {
                line += text;
                return;
            }
            line += '"';
            for (const char c: text) {
                if (c == '"') {
                    line += '"';
                }
                line += c;
            }
            line += '"';
        }

        template<typename Duration>
        void append_time(std::string& line, const std::int64_t count, const bool utc, const CsvTimes times) {
            const std::chrono::sys_time<Duration> at{Duration(count)};
            if (times == CsvTimes::epoch_ms) {
                std::format_to(std::back_inserter(line), "{}", std::chrono::floor<std::chrono::milliseconds>(at).time_since_epoch().count());
            } else {
                std::format_to(std::back_inserter(line), "{:%FT%T}{}", at, utc ? "Z" : "");
            }
        }

        template<typename Array>
        void append_number(std::string& line, const arrow::Array& values, const std::int64_t row) {
            std::format_to(std::back_inserter(line), "{}", static_cast<const Array&>(values).Value(row));
        }

        // The value at `row` of `values`, as the dump writes it; nothing for a null.
        void append_value(std::string& line, const arrow::Array& values, const std::int64_t row, const CsvTimes times, std::string& scratch) {
            if (values.IsNull(row)) {
                return;
            }
            switch (values.type_id()) {
                case arrow::Type::DICTIONARY: {
                    const auto& encoded = static_cast<const arrow::DictionaryArray&>(values);
                    append_value(line, *encoded.dictionary(), encoded.GetValueIndex(row), times, scratch);
                    return;
                }
                case arrow::Type::STRING:       append_quoted(line, static_cast<const arrow::StringArray&>(values).GetView(row)); return;
                case arrow::Type::LARGE_STRING: append_quoted(line, static_cast<const arrow::LargeStringArray&>(values).GetView(row)); return;
                case arrow::Type::STRING_VIEW:  append_quoted(line, static_cast<const arrow::StringViewArray&>(values).GetView(row)); return;
                case arrow::Type::BOOL:         line += static_cast<const arrow::BooleanArray&>(values).Value(row) ? "true" : "false"; return;
                case arrow::Type::INT8:         append_number<arrow::Int8Array>(line, values, row); return;
                case arrow::Type::INT16:        append_number<arrow::Int16Array>(line, values, row); return;
                case arrow::Type::INT32:        append_number<arrow::Int32Array>(line, values, row); return;
                case arrow::Type::INT64:        append_number<arrow::Int64Array>(line, values, row); return;
                case arrow::Type::UINT8:        append_number<arrow::UInt8Array>(line, values, row); return;
                case arrow::Type::UINT16:       append_number<arrow::UInt16Array>(line, values, row); return;
                case arrow::Type::UINT32:       append_number<arrow::UInt32Array>(line, values, row); return;
                case arrow::Type::UINT64:       append_number<arrow::UInt64Array>(line, values, row); return;
                case arrow::Type::FLOAT:        append_number<arrow::FloatArray>(line, values, row); return;
                case arrow::Type::DOUBLE:       append_number<arrow::DoubleArray>(line, values, row); return;
                case arrow::Type::DECIMAL32:
                case arrow::Type::DECIMAL64:
                case arrow::Type::DECIMAL128:
                case arrow::Type::DECIMAL256:   line += *details::plain_decimal(values, row, scratch); return;
                case arrow::Type::TIMESTAMP: {
                    const auto& type = static_cast<const arrow::TimestampType&>(*values.type());
                    const std::int64_t count = static_cast<const arrow::TimestampArray&>(values).Value(row);
                    const bool utc = !type.timezone().empty(); // an instant, kept as UTC whatever zone it names
                    switch (type.unit()) {
                        case arrow::TimeUnit::SECOND: append_time<std::chrono::seconds>(line, count, utc, times); return;
                        case arrow::TimeUnit::MILLI:  append_time<std::chrono::milliseconds>(line, count, utc, times); return;
                        case arrow::TimeUnit::MICRO:  append_time<std::chrono::microseconds>(line, count, utc, times); return;
                        case arrow::TimeUnit::NANO:   append_time<std::chrono::nanoseconds>(line, count, utc, times); return;
                    }
                    return;
                }
                default: {
                    // Of what libstore never writes, as Arrow writes it.
                    const auto scalar = values.GetScalar(row);
                    append_quoted(line, scalar.ok() ? (*scalar)->ToString() : scalar.status().ToString());
                    return;
                }
            }
        }

        [[nodiscard]]
        std::expected<void, StoreError> flush(std::string& lines, std::ostream& out) {
            out.write(lines.data(), static_cast<std::streamsize>(lines.size()));
            lines.clear();
            if (!out) {
                return std::unexpected(StoreError{StoreErrc::write_failed, "the output could not be written"});
            }
            return {};
        }
    }

    std::expected<std::uint64_t, StoreError> dump_csv(const std::span<const std::filesystem::path> files, const CsvDumpOptions& options, std::ostream& out) {
        std::uint64_t written = 0;
        std::string lines;
        std::string scratch;
        std::optional<Fields> first; // the columns of the first file, which every other must have
        for (const std::filesystem::path& path: files) {
            // Once the head is written, the files after are not opened; the first always is,
            // for its header.
            if (first && options.head && written >= *options.head) {
                break;
            }
            auto file = open(path, options.columns);
            if (!file) {
                return std::unexpected(file.error());
            }
            if (!first) {
                if (options.header) {
                    for (std::size_t i = 0; i < file->fields.size(); ++i) {
                        if (i > 0) {
                            lines += ',';
                        }
                        append_quoted(lines, file->fields[i]->name());
                    }
                    lines += '\n';
                }
            } else if (const auto same = same_columns(path, *file, *first, options.columns.empty()); !same) {
                return std::unexpected(same.error());
            }
            for (int group = 0; group < file->reader->num_row_groups(); ++group) {
                if (options.head && written >= *options.head) {
                    break;
                }
                // A row group at a time, as ParquetRows reads: a reader of several holds them
                // all until it is through.
                auto batches = file->reader->GetRecordBatchReader({group}, file->leaves);
                if (!batches.ok()) {
                    return std::unexpected(error_of(path, StoreErrc::read_failed, batches.status().ToString()));
                }
                // Each column by its name in what the reader gives, whatever order it gives them in.
                std::vector<int> slots;
                for (const auto& field: file->fields) {
                    slots.push_back((*batches)->schema()->GetFieldIndex(field->name()));
                }
                while (!options.head || written < *options.head) {
                    auto batch = (*batches)->Next();
                    if (!batch.ok()) {
                        return std::unexpected(error_of(path, StoreErrc::read_failed, batch.status().ToString()));
                    }
                    if (!*batch) {
                        break;
                    }
                    const arrow::RecordBatch& rows = **batch;
                    for (std::int64_t row = 0; row < rows.num_rows() && (!options.head || written < *options.head); ++row) {
                        for (std::size_t i = 0; i < slots.size(); ++i) {
                            if (i > 0) {
                                lines += ',';
                            }
                            append_value(lines, *rows.column(slots[i]), row, options.times, scratch);
                        }
                        lines += '\n';
                        ++written;
                    }
                    if (const auto flushed = flush(lines, out); !flushed) {
                        return std::unexpected(flushed.error());
                    }
                }
            }
            if (!first) {
                first = std::move(file->fields);
            }
        }
        if (const auto flushed = flush(lines, out); !flushed) {
            return std::unexpected(flushed.error());
        }
        return written;
    }
}
