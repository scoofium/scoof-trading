#include "csv/CsvToolOptions.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <limits>
#include <string>
#include <utility>

#include "cli/ArgScanner.h"
#include "cli/OptionValues.h"
#include "store/csv/CsvTimes.h"

namespace scoof::csv {
    namespace {
        // The columns `list` names, comma separated, each once.
        [[nodiscard]]
        std::expected<std::vector<std::string>, cli::OptionError> columns_list(const std::string_view name, const std::string_view list) {
            const auto parts = cli::list(name, list, "the names of columns");
            if (!parts) {
                return std::unexpected(parts.error());
            }
            std::vector<std::string> out;
            for (const std::string_view part: *parts) {
                if (std::ranges::contains(out, part)) {
                    return std::unexpected(cli::OptionError{cli::OptionErrc::conflict, std::format("{} {}: {} named twice", name, list, part)});
                }
                out.emplace_back(part);
            }
            return out;
        }
    }

    std::expected<CsvToolOptions, cli::OptionError> parse_csv_options(const std::span<const std::string_view> args) {
        CsvToolOptions options;
        cli::ArgScanner scanner(args);
        while (const auto arg = scanner.next()) {
            if (scanner.operand()) {
                options.files.emplace_back(*arg);
            } else if (*arg == "--help" || *arg == "-h") {
                options.help = true;
            } else if (*arg == "--no-header") {
                options.dump.header = false;
            } else if (*arg == "--epoch") {
                options.dump.times = store::CsvTimes::epoch_ms;
            } else if (*arg == "--head" || *arg == "--columns") {
                const auto value = scanner.value();
                if (!value) {
                    return std::unexpected(value.error());
                }
                if (*arg == "--head") {
                    const auto head = cli::whole<std::uint64_t>(*arg, *value, "a number of rows", 0, std::numeric_limits<std::uint64_t>::max());
                    if (!head) {
                        return std::unexpected(head.error());
                    }
                    options.dump.head = *head;
                } else {
                    auto columns = columns_list(*arg, *value);
                    if (!columns) {
                        return std::unexpected(std::move(columns.error()));
                    }
                    options.dump.columns = std::move(*columns);
                }
            } else {
                return std::unexpected(scanner.unknown());
            }
        }
        if (!options.help && options.files.empty()) {
            return std::unexpected(cli::OptionError{cli::OptionErrc::missing_value, "a Parquet file to write must be given"});
        }
        return options;
    }
}
