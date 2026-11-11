#pragma once

#include <expected>
#include <filesystem>
#include <span>

#include "downloader/DownloaderError.h"
#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/instrument/Instrument.h"

namespace scoof::downloader {
    // Writes `bars`, a day's of `bar_type`, oldest first, as the Parquet file `file`, a row each
    // by the schema of Bar, its decimal columns at `instrument`'s precisions, and in the file's
    // metadata the instrument, as the venue listed it (store/metadata/InstrumentMetadata.h),
    // and the bar type (store/metadata/BarTypeMetadata.h). No bars make a file of no rows,
    // which says of the day that the venue has none, so that it is not fetched again; it says
    // what it is of all the same. Refuses a bar type of another instrument, or a bar of
    // another type, writing nothing.
    //
    // The file is written as "<file>.part", and renamed to `file` once complete, so that a file
    // of that name is always a whole one; what a run stopped midway left is replaced. A file
    // that fails leaves neither behind.
    //
    // Each row has the bar's times as they are: ts_venue when it closed, and ts_local when it was
    // fetched, however long after. So ts_local says nothing of the bar's delay: a replay goes by
    // ts_venue, as sim::time_of() does.
    [[nodiscard]]
    std::expected<void, DownloaderError> write_bars_file(const std::filesystem::path& file, const BarType& bar_type, std::span<const Bar> bars, const Instrument& instrument);
}
