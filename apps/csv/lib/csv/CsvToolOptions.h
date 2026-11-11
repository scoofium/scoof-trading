#pragma once

#include <expected>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

#include "cli/OptionError.h"
#include "store/csv/CsvDumpOptions.h"

namespace scoof::csv {
    // What scoof_csv is asked to write, from its command line.
    struct CsvToolOptions final {
        // The Parquet files, their rows written in this order, as one.
        std::vector<std::filesystem::path> files{};
        store::CsvDumpOptions dump{};
        bool help = false;
    };

    // The options, for a program's usage after its own name.
    inline constexpr std::string_view CSV_USAGE =
        "  [--head N] [--columns LIST] [--no-header] [--epoch] FILE...\n"
        "  writes the rows of the Parquet files, one after the other, to the standard output as CSV, as they are stored:\n"
        "  decimals as their exact digits, times as 2026-11-01T10:00:00.250Z, a book's levels a line each\n"
        "  FILE: every one must have the columns of the first, of the same types\n"
        "  --head: the most rows written, of all the files together; all of them if not given\n"
        "  --columns: comma separated, the columns written, in that order; every one of the first file's if not given\n"
        "  --no-header: no first line of the columns' names\n"
        "  --epoch: times as milliseconds since the epoch";

    // The options `args` give, the program's name not among them. Why not, for an option it
    // does not know, a value missing or not what its option takes, a column named twice, or
    // no file.
    [[nodiscard]]
    std::expected<CsvToolOptions, cli::OptionError> parse_csv_options(std::span<const std::string_view> args);
}
