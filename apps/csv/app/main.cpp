// scoof_csv: the rows of Parquet files, as CSV, to the standard output, so that what a file
// holds can be looked at, piped through grep or awk, or diffed. See csv/CsvToolOptions.h for
// the options, and store/csv/CsvDump.h for what is written. It knows no venue and no record:
// a file's rows as they are stored. Exits 0 once every row asked for is written, 1 if a file
// cannot be read, or has not the columns of the first, or the output cannot be written, 2 for
// options it cannot take.

#include <cstdio>
#include <iostream>
#include <print>
#include <string_view>
#include <vector>

#include "csv/CsvToolOptions.h"
#include "store/csv/CsvDump.h"

int main(const int argc, char** argv) {
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = scoof::csv::parse_csv_options(args);
    if (!options) {
        std::println(stderr, "error: {}\nusage: {}\n{}", options.error().detail, argv[0], scoof::csv::CSV_USAGE);
        return 2;
    }
    if (options->help) {
        std::println("usage: {}\n{}", argv[0], scoof::csv::CSV_USAGE);
        return 0;
    }
    // The rows go through std::cout alone, so it need not keep in step with C's stdout.
    static_cast<void>(std::ios::sync_with_stdio(false));
    const auto written = scoof::store::dump_csv(options->files, options->dump, std::cout);
    std::cout.flush();
    if (!written) {
        std::println(stderr, "error: {}", written.error().detail);
        return 1;
    }
    return 0;
}
