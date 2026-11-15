// The inspector: what Parquet files hold, from their footers alone, none of their rows read.
// See inspector/InspectorOptions.h for the options.
//
// A file is reported in full: its rows, the instrument its metadata holds and whether the model
// takes it, of a file of bars their type, its columns, the times they span, and its other
// metadata. A directory, as the
// collector's or the downloader's, has each of its directories of Parquet files listed a file a
// line, with what does not hold together. It knows no venue: a file says what it is of.
// Exits 0 once everything is reported, 1 if a file cannot be read or holds an instrument the
// model refuses or a bar type that is none, or a path is neither file nor directory, 2 for
// options it cannot take.

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <print>
#include <string_view>
#include <system_error>
#include <vector>

#include "inspector/DirectoryInspection.h"
#include "inspector/FindingKind.h"
#include "inspector/InspectedFile.h"
#include "inspector/InspectorOptions.h"
#include "inspector/Report.h"

namespace {
    namespace inspector = scoof::inspector;

    // Reports the file at `path`; whether it is as a backtest could read it.
    bool report_file(const std::filesystem::path& path, const inspector::ReportDetail& detail) {
        const inspector::InspectedFile file = inspector::inspect_file(path);
        std::print("{}", inspector::file_report(file, detail));
        return file.summary && file.instrument && file.bar_type;
    }

    // Reports each directory of Parquet files under `root`; whether none of their findings is
    // a failure.
    bool report_directories(const std::filesystem::path& root) {
        const auto directories = inspector::parquet_directories(root);
        if (directories.empty()) {
            std::println("{}: no Parquet files", root.string());
            return true;
        }
        bool fine = true;
        for (std::size_t i = 0; i < directories.size(); ++i) {
            const inspector::DirectoryInspection inspection = inspector::inspect_directory(directories[i]);
            std::print("{}{}", i == 0 ? "" : "\n", inspector::directory_report(inspection));
            for (const auto& finding: inspection.findings) {
                fine = fine && !inspector::is_failure(finding.kind);
            }
        }
        return fine;
    }
}

int main(const int argc, char** argv) {
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = inspector::parse_inspector_options(args);
    if (!options) {
        std::println(stderr, "error: {}\nusage: {}\n{}", options.error().detail, argv[0], inspector::INSPECTOR_USAGE);
        return 2;
    }
    if (options->help) {
        std::println("usage: {}\n{}", argv[0], inspector::INSPECTOR_USAGE);
        return 0;
    }
    bool fine = true;
    for (std::size_t i = 0; i < options->paths.size(); ++i) {
        const std::filesystem::path& path = options->paths[i];
        if (i > 0) {
            std::println("");
        }
        std::error_code error;
        if (std::filesystem::is_directory(path, error)) {
            fine = report_directories(path) && fine;
        } else if (std::filesystem::is_regular_file(path, error)) {
            fine = report_file(path, options->detail) && fine;
        } else {
            std::println(stderr, "error: {}: {}", path.string(), error ? error.message() : "neither a file nor a directory");
            fine = false;
        }
    }
    return fine ? 0 : 1;
}
