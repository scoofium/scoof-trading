#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <ostream>
#include <span>

#include "store/StoreError.h"
#include "store/csv/CsvDumpOptions.h"

namespace scoof::store {
    // Writes the rows of `files`, one after the other, to `out` as CSV (RFC 4180, lines ended
    // by "\n"), as `options` say: a row a line, a value as it is stored, of no type of its own
    // but text, so that what a file holds can be looked at, piped or diffed. A book file's rows
    // are its levels, a level a line, as on disk.
    //
    // Text is quoted only where it holds a comma, a quote or a line's end, its quotes doubled;
    // decimals are their exact digits at their scale, never through a double; doubles the
    // shortest digits that read back as them; times as `options.times` says; a null is
    // nothing. Values of other types are as Arrow writes them.
    //
    // Reads a row group of a file at a time, so a file of any size is never held whole. Every
    // file must have the columns the first has, of the same types, those of `options.columns`
    // where it names them, or exactly the first's where not. Fails as a file cannot be opened
    // or read, or does not have them, or for a column of a nested type, a list or a struct,
    // which no line can hold, or once `out` fails; what was written by then stays written.
    // How many rows were written, when it does not fail.
    [[nodiscard]]
    std::expected<std::uint64_t, StoreError> dump_csv(std::span<const std::filesystem::path> files, const CsvDumpOptions& options, std::ostream& out);
}
