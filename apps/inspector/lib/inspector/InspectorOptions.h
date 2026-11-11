#pragma once

#include <expected>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

#include "inspector/InspectorError.h"
#include "inspector/ReportDetail.h"

namespace scoof::inspector {
    // What the inspector is asked to look at, from its command line.
    struct InspectorOptions final {
        // Parquet files, each reported in full, and directories, each of their directories that
        // holds Parquet files listed a file a line, with what does not hold together.
        std::vector<std::filesystem::path> paths{};
        ReportDetail detail{};
        bool help = false;
    };

    // The options, for a program's usage after its own name.
    inline constexpr std::string_view INSPECTOR_USAGE =
        "  [--columns] [--raw] PATH...\n"
        "  PATH: a Parquet file, reported in full: its rows, the instrument its metadata holds, of bars their type, its\n"
        "        columns, their times and its other metadata; or a directory, every directory under it of Parquet files\n"
        "        listed a file a line, with what does not hold together: unfinished .part files, files of no instrument or\n"
        "        of another than the directory's, bars not of their file's instrument or name, and where the instrument\n"
        "        they say changes\n"
        "  --columns: of a file, what each column costs, its bytes before and after compression and its encodings\n"
        "  --raw: of a file, every value of its metadata as it is, Arrow's schema too";

    // The options `args` give, the program's name not among them. Why not, for an option it
    // does not know, or no path.
    [[nodiscard]]
    std::expected<InspectorOptions, InspectorError> parse_inspector_options(std::span<const std::string_view> args);
}
