#include "csv/CsvToolOptions.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <ranges>
#include <string>
#include <utility>

#include "store/csv/CsvTimes.h"
#include "tools/str/WholeNumber.h"

namespace scoof::csv {
    namespace {
        // The columns `list` names, comma separated, each once.
        std::expected<std::vector<std::string>, CsvError> columns_list(const std::string_view list) {
            std::vector<std::string> out;
            for (const auto part: std::views::split(list, ',')) {
                const std::string_view name(part.begin(), part.end());
                if (name.empty()) {
                    return std::unexpected(CsvError{CsvErrc::invalid_value, std::format("--columns {}: a column's name, not nothing", list)});
                }
                if (std::ranges::contains(out, name)) {
                    return std::unexpected(CsvError{CsvErrc::conflict, std::format("--columns {}: {} named twice", list, name)});
                }
                out.emplace_back(name);
            }
            if (out.empty()) {
                return std::unexpected(CsvError{CsvErrc::invalid_value, "--columns: the names of columns, not nothing"});
            }
            return out;
        }
    }

    std::expected<CsvToolOptions, CsvError> parse_csv_options(const std::span<const std::string_view> args) {
        CsvToolOptions options;
        bool files_only = false;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const std::string_view arg = args[i];
            if (files_only || !arg.starts_with("-") || arg == "-") {
                options.files.emplace_back(arg);
                continue;
            }
            if (arg == "--") { // what follows is files, even those that start with "-"
                files_only = true;
            } else if (arg == "--help" || arg == "-h") {
                options.help = true;
            } else if (arg == "--no-header") {
                options.dump.header = false;
            } else if (arg == "--epoch") {
                options.dump.times = store::CsvTimes::epoch_ms;
            } else if (arg == "--head" || arg == "--columns") {
                if (i + 1 == args.size()) {
                    return std::unexpected(CsvError{CsvErrc::missing_value, std::format("{} needs a value", arg)});
                }
                const std::string_view value = args[++i];
                if (arg == "--head") {
                    const auto head = whole_number<std::uint64_t>(value);
                    if (!head) {
                        return std::unexpected(CsvError{CsvErrc::invalid_value, std::format("--head {}: a number of rows", value)});
                    }
                    options.dump.head = *head;
                } else {
                    auto columns = columns_list(value);
                    if (!columns) {
                        return std::unexpected(std::move(columns.error()));
                    }
                    options.dump.columns = std::move(*columns);
                }
            } else {
                return std::unexpected(CsvError{CsvErrc::unknown_option, std::format("{}: no such option", arg)});
            }
        }
        if (!options.help && options.files.empty()) {
            return std::unexpected(CsvError{CsvErrc::missing_value, "a Parquet file to write must be given"});
        }
        return options;
    }
}
