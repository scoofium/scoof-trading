#pragma once

#include <expected>
#include <filesystem>
#include <span>

#include "downloader/DownloaderError.h"
#include "model/bar/Bar.h"
#include "model/instrument/InstrumentSpec.h"

namespace scoof::downloader {
    // Writes `bars`, a day's, oldest first, as the Parquet file `file`, a row each by the schema
    // of Bar, its decimal columns at `instrument`'s precisions. No bars make a file of no rows,
    // which says of the day that the venue has none, so that it is not fetched again.
    //
    // The file is written as "<file>.part", and renamed to `file` once complete, so that a file
    // of that name is always a whole one; what a run stopped midway left is replaced. A file
    // that fails leaves neither behind.
    //
    // Each row's ts_local is its ts_venue, the time the bar closed. What the venue's history gives
    // as ts_local is the time it was fetched, the same for a day's bars however long ago they
    // closed, where a replay takes ts_local for the time the bar became known.
    [[nodiscard]]
    std::expected<void, DownloaderError> write_bars_file(const std::filesystem::path& file, std::span<const Bar> bars, const InstrumentSpec& instrument);
}
