#include "store/metadata/FileSummary.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <arrow/util/compression.h>
#include <parquet/schema.h>
#include <parquet/statistics.h>
#include <parquet/types.h>

#include "store/details/ParquetFooter.h"

namespace scoof::store {
    namespace {
        using Milliseconds = std::chrono::sys_time<std::chrono::milliseconds>;

        // A column's type as people read it: its logical type where it has one, its physical
        // one where not. Parquet's own names of logical types are long-winded
        // ("Timestamp(isAdjustedToUTC=true, timeUnit=milliseconds, ...)"), so the common ones
        // are shortened.
        std::string type_of(const parquet::ColumnDescriptor& column) {
            const auto& logical = column.logical_type();
            if (!logical || logical->is_none() || logical->is_invalid()) {
                return parquet::TypeToString(column.physical_type());
            }
            if (logical->is_decimal()) {
                const auto& decimal = static_cast<const parquet::DecimalLogicalType&>(*logical);
                return std::format("DECIMAL({}, {})", decimal.precision(), decimal.scale());
            }
            if (logical->is_timestamp()) {
                const auto& timestamp = static_cast<const parquet::TimestampLogicalType&>(*logical);
                const char* unit = "?";
                switch (timestamp.time_unit()) {
                    case parquet::LogicalType::TimeUnit::MILLIS: unit = "ms"; break;
                    case parquet::LogicalType::TimeUnit::MICROS: unit = "us"; break;
                    case parquet::LogicalType::TimeUnit::NANOS:  unit = "ns"; break;
                    case parquet::LogicalType::TimeUnit::UNKNOWN: break;
                }
                return timestamp.is_adjusted_to_utc() ? std::format("TIMESTAMP({}, UTC)", unit) : std::format("TIMESTAMP({})", unit);
            }
            if (logical->is_string()) {
                return "STRING";
            }
            if (logical->is_int()) {
                const auto& integer = static_cast<const parquet::IntLogicalType&>(*logical);
                return std::format("INT({}, {})", integer.bit_width(), integer.is_signed() ? "signed" : "unsigned");
            }
            return logical->ToString();
        }

        // A value of a TIMESTAMP column of `unit`, to the millisecond, earlier where it falls
        // between two.
        [[nodiscard]]
        std::optional<Milliseconds> to_time(const std::int64_t count, const parquet::LogicalType::TimeUnit::unit unit) {
            using namespace std::chrono;
            switch (unit) {
                case parquet::LogicalType::TimeUnit::MILLIS: return Milliseconds(milliseconds(count));
                case parquet::LogicalType::TimeUnit::MICROS: return floor<milliseconds>(sys_time<microseconds>(microseconds(count)));
                case parquet::LogicalType::TimeUnit::NANOS:  return floor<milliseconds>(sys_time<nanoseconds>(nanoseconds(count)));
                case parquet::LogicalType::TimeUnit::UNKNOWN: break;
            }
            return std::nullopt;
        }

        // What every row group's statistics of `column` say of it, of those it can be said of.
        struct Accumulated final {
            bool all_count_nulls = true;
            std::int64_t nulls = 0;
            bool all_have_times = true;
            std::optional<ColumnTimes> times{};
        };

        void accumulate(Accumulated& into, const parquet::Statistics* statistics, const parquet::ColumnDescriptor& column, const std::int64_t rows) {
            if (statistics == nullptr || !statistics->HasNullCount()) {
                into.all_count_nulls = false;
            } else {
                into.nulls += statistics->null_count();
            }
            const auto& logical = column.logical_type();
            if (!logical || !logical->is_timestamp() || column.physical_type() != parquet::Type::INT64) {
                into.all_have_times = false;
                return;
            }
            if (rows == 0) {
                return; // a row group of none says nothing, and takes nothing away
            }
            if (statistics == nullptr || !statistics->HasMinMax()) {
                into.all_have_times = false;
                return;
            }
            const auto unit = static_cast<const parquet::TimestampLogicalType&>(*logical).time_unit();
            const auto& typed = static_cast<const parquet::Int64Statistics&>(*statistics);
            const auto least = to_time(typed.min(), unit);
            const auto greatest = to_time(typed.max(), unit);
            if (!least || !greatest) {
                into.all_have_times = false;
                return;
            }
            if (!into.times) {
                into.times = ColumnTimes{.least = *least, .greatest = *greatest};
            } else {
                into.times->least = std::min(into.times->least, *least);
                into.times->greatest = std::max(into.times->greatest, *greatest);
            }
        }
    }

    std::expected<FileSummary, StoreError> read_file_summary(const std::filesystem::path& path) {
        const auto footer = details::read_footer(path);
        if (!footer) {
            return std::unexpected(footer.error());
        }
        const parquet::FileMetaData& file = **footer;
        FileSummary summary{.rows = file.num_rows(), .row_groups = file.num_row_groups(), .created_by = file.created_by(), .metadata = details::key_values(file)};
        const parquet::SchemaDescriptor& schema = *file.schema();
        std::vector<Accumulated> accumulated(static_cast<std::size_t>(schema.num_columns()));
        summary.columns.reserve(accumulated.size());
        for (int i = 0; i < schema.num_columns(); ++i) {
            const parquet::ColumnDescriptor& column = *schema.Column(i);
            ColumnSummary& out = summary.columns.emplace_back(ColumnSummary{.name = column.path()->ToDotString(), .type = type_of(column)});
            if (const auto& logical = column.logical_type(); logical && logical->is_decimal()) {
                out.scale = static_cast<const parquet::DecimalLogicalType&>(*logical).scale();
            }
        }
        for (int group = 0; group < file.num_row_groups(); ++group) {
            const auto row_group = file.RowGroup(group);
            for (int i = 0; i < row_group->num_columns(); ++i) {
                const auto chunk = row_group->ColumnChunk(i);
                ColumnSummary& out = summary.columns[static_cast<std::size_t>(i)];
                out.compressed_bytes += chunk->total_compressed_size();
                out.uncompressed_bytes += chunk->total_uncompressed_size();
                for (const auto encoding: chunk->encodings()) {
                    std::string name = parquet::EncodingToString(encoding);
                    if (!std::ranges::contains(out.encodings, name)) {
                        out.encodings.push_back(std::move(name));
                    }
                }
                if (out.compression.empty()) {
                    out.compression = arrow::util::Codec::GetCodecAsString(chunk->compression());
                }
                const auto statistics = chunk->is_stats_set() ? chunk->statistics() : nullptr;
                accumulate(accumulated[static_cast<std::size_t>(i)], statistics.get(), *schema.Column(i), row_group->num_rows());
            }
        }
        for (std::size_t i = 0; i < summary.columns.size(); ++i) {
            ColumnSummary& out = summary.columns[i];
            std::ranges::sort(out.encodings);
            const Accumulated& seen = accumulated[i];
            if (seen.all_count_nulls && file.num_row_groups() > 0) {
                out.nulls = seen.nulls;
            }
            if (seen.all_have_times) {
                out.times = seen.times;
            }
        }
        return summary;
    }
}
