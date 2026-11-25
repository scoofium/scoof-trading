#include "inspector/Report.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#include "model/domain/InstrumentId.h"
#include "store/metadata/ColumnSummary.h"
#include "store/metadata/BarTypeMetadata.h"
#include "store/metadata/ColumnTimes.h"
#include "store/metadata/InstrumentMetadata.h"

namespace scoof::inspector {
    namespace {
        // Arrow's schema, which every file Arrow writes holds: long, and nothing people read.
        constexpr std::string_view ARROW_SCHEMA = "ARROW:schema";

        // The columns that say when a row happened, in the order they are looked for: a
        // file's own, then its old name, of files written before the rename.
        constexpr std::string_view TIME_COLUMNS[] = {"ts_venue", "ts_event"};

        std::string bytes_text(const std::uintmax_t bytes) {
            constexpr std::string_view UNITS[] = {"KiB", "MiB", "GiB", "TiB"};
            if (bytes < 1024) {
                return std::format("{} B", bytes);
            }
            double value = static_cast<double>(bytes) / 1024.0;
            std::size_t unit = 0;
            while (value >= 1024.0 && unit + 1 < std::size(UNITS)) {
                value /= 1024.0;
                ++unit;
            }
            return std::format("{:.1f} {}", value, UNITS[unit]);
        }

        std::string times_text(const store::ColumnTimes& times) {
            return std::format("{:%F %T} .. {:%F %T}", times.least, times.greatest);
        }

        // When a file's rows happened, by the first of TIME_COLUMNS it has times of, else by
        // its first column that has.
        [[nodiscard]]
        std::optional<store::ColumnTimes> file_times(const store::FileSummary& summary) {
            for (const std::string_view name: TIME_COLUMNS) {
                const auto found = std::ranges::find(summary.columns, name, &store::ColumnSummary::name);
                if (found != summary.columns.end() && found->times) {
                    return found->times;
                }
            }
            const auto any = std::ranges::find_if(summary.columns, [](const store::ColumnSummary& column) { return column.times.has_value(); });
            return any == summary.columns.end() ? std::nullopt : any->times;
        }

        std::string plural(const std::int64_t count, const std::string_view one, const std::string_view many) {
            return std::format("{} {}", count, count == 1 ? one : many);
        }

        std::string kind_of(const Instrument& instrument) {
            return std::visit([]<typename Kind>(const Kind&) -> std::string {
                if constexpr (std::is_same_v<Kind, CurrencyPair>) {
                    return "pair";
                } else if constexpr (std::is_same_v<Kind, CryptoPerpetual>) {
                    return "perpetual";
                } else {
                    return "future";
                }
            }, instrument);
        }

        void instrument_section(std::string& out, const InspectedFile& file, const store::FileSummary& summary) {
            if (!file.instrument) {
                std::format_to(std::back_inserter(out), "  instrument refused: {}\n", file.instrument.error().detail);
            } else if (!*file.instrument) {
                out += "  no instrument: written before files held theirs, or by another writer\n";
                return;
            } else {
                std::format_to(std::back_inserter(out), "  instrument {}, a {}, as the model takes it\n", spec_of(**file.instrument).id().value(), kind_of(**file.instrument));
            }
            std::size_t width = 0;
            for (const auto& [key, value]: summary.metadata) {
                if (key.starts_with(store::INSTRUMENT_METADATA_PREFIX)) {
                    width = std::max(width, key.size() - store::INSTRUMENT_METADATA_PREFIX.size());
                }
            }
            for (const auto& [key, value]: summary.metadata) {
                if (key.starts_with(store::INSTRUMENT_METADATA_PREFIX)) {
                    std::format_to(std::back_inserter(out), "    {:<{}}  {}\n", std::string_view(key).substr(store::INSTRUMENT_METADATA_PREFIX.size()), width, value);
                }
            }
        }

        // Of a file of bars, what bars they are; nothing of another file.
        void bars_section(std::string& out, const InspectedFile& file) {
            if (!file.bar_type) {
                std::format_to(std::back_inserter(out), "  bars refused: {}\n", file.bar_type.error().detail);
            } else if (*file.bar_type) {
                std::format_to(std::back_inserter(out), "  bars {}\n", (*file.bar_type)->to_string());
            }
        }

        void columns_section(std::string& out, const store::FileSummary& summary, const ReportDetail& detail) {
            out += "  columns:\n";
            std::size_t name_width = 0;
            std::size_t type_width = 0;
            std::int64_t total = 0;
            for (const auto& column: summary.columns) {
                name_width = std::max(name_width, column.name.size());
                type_width = std::max(type_width, column.type.size());
                total += column.compressed_bytes;
            }
            for (const auto& column: summary.columns) {
                std::string line = std::format("    {:<{}}  {:<{}}", column.name, name_width, column.type, type_width);
                if (detail.columns) {
                    std::string encodings;
                    for (const auto& encoding: column.encodings) {
                        encodings += encodings.empty() ? encoding : "," + encoding;
                    }
                    const double share = total > 0 ? 100.0 * static_cast<double>(column.compressed_bytes) / static_cast<double>(total) : 0.0;
                    std::format_to(std::back_inserter(line), "  {:>10} ({:5.1f}%) of {:>10}, {} {}", bytes_text(static_cast<std::uintmax_t>(column.compressed_bytes)), share,
                                   bytes_text(static_cast<std::uintmax_t>(column.uncompressed_bytes)), column.compression, encodings);
                }
                if (column.nulls && *column.nulls > 0) {
                    std::format_to(std::back_inserter(line), "  {}", plural(*column.nulls, "null", "nulls"));
                }
                if (column.times) {
                    std::format_to(std::back_inserter(line), "  {}", times_text(*column.times));
                }
                // A column of nothing more leaves its type's padding: none at the line's end.
                line.erase(line.find_last_not_of(' ') + 1);
                out += line;
                out += '\n';
            }
        }

        // Whether a key of the metadata is said before the rest of it, of the instrument or the bars.
        bool is_said_above(const std::string_view key) {
            return key.starts_with(store::INSTRUMENT_METADATA_PREFIX) || key == store::BAR_TYPE_METADATA_KEY;
        }

        void metadata_section(std::string& out, const store::FileSummary& summary, const ReportDetail& detail) {
            std::size_t width = 0;
            for (const auto& [key, value]: summary.metadata) {
                if (!is_said_above(key)) {
                    width = std::max(width, key.size());
                }
            }
            if (width == 0) {
                return;
            }
            out += "  metadata:\n";
            for (const auto& [key, value]: summary.metadata) {
                if (is_said_above(key)) {
                    continue;
                }
                if (key == ARROW_SCHEMA && !detail.raw) {
                    std::format_to(std::back_inserter(out), "    {:<{}}  {}, --raw shows it\n", key, width, bytes_text(value.size()));
                } else {
                    std::format_to(std::back_inserter(out), "    {:<{}}  {}\n", key, width, value);
                }
            }
        }
    }

    std::string file_report(const InspectedFile& file, const ReportDetail& detail) {
        std::string out = file.path.string() + '\n';
        if (!file.summary) {
            std::format_to(std::back_inserter(out), "  unreadable: {}\n", file.summary.error().detail);
            return out;
        }
        const store::FileSummary& summary = *file.summary;
        std::format_to(std::back_inserter(out), "  {} in {}", plural(summary.rows, "row", "rows"), plural(summary.row_groups, "row group", "row groups"));
        if (file.bytes) {
            std::format_to(std::back_inserter(out), ", {}", bytes_text(*file.bytes));
        }
        if (!summary.created_by.empty()) {
            std::format_to(std::back_inserter(out), ", written by {}", summary.created_by);
        }
        out += '\n';
        instrument_section(out, file, summary);
        bars_section(out, file);
        columns_section(out, summary, detail);
        metadata_section(out, summary, detail);
        return out;
    }

    std::string directory_report(const DirectoryInspection& inspection) {
        std::int64_t rows = 0;
        std::uintmax_t bytes = 0;
        std::optional<InstrumentId> instrument{};
        std::size_t name_width = 0;
        std::size_t rows_width = 0;
        for (const InspectedFile& file: inspection.files) {
            name_width = std::max(name_width, file.path.filename().string().size());
            bytes += file.bytes.value_or(0);
            if (file.summary) {
                rows += file.summary->rows;
                rows_width = std::max(rows_width, std::format("{}", file.summary->rows).size());
            }
            if (file.instrument && *file.instrument) {
                instrument = spec_of(**file.instrument).id(); // the last's, as the latest listed it
            }
        }
        std::string out = std::format("{}: {}, {}, {}", inspection.directory.string(), plural(static_cast<std::int64_t>(inspection.files.size()), "file", "files"),
                                      plural(rows, "row", "rows"), bytes_text(bytes));
        if (instrument) {
            std::format_to(std::back_inserter(out), ", of {}", instrument->value());
        }
        out += '\n';
        for (const InspectedFile& file: inspection.files) {
            std::format_to(std::back_inserter(out), "  {:<{}}", file.path.filename().string(), name_width);
            if (!file.summary) {
                out += "  unreadable\n";
                continue;
            }
            std::format_to(std::back_inserter(out), "  {:>{}} {:<4}  {:>10}", file.summary->rows, rows_width, file.summary->rows == 1 ? "row" : "rows",
                           file.bytes ? bytes_text(*file.bytes) : "?");
            if (const auto times = file_times(*file.summary); times) {
                std::format_to(std::back_inserter(out), "  {}", times_text(*times));
            }
            out += '\n';
        }
        for (const Finding& finding: inspection.findings) {
            std::format_to(std::back_inserter(out), "  {}{}{}: {}\n", to_string(finding.kind), finding.file.empty() ? "" : " ", finding.file, finding.detail);
        }
        return out;
    }
}
