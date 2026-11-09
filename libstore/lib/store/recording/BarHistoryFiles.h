#pragma once

#include <expected>
#include <filesystem>
#include <vector>

#include "model/bar/BarSpecification.h"
#include "model/domain/InstrumentId.h"
#include "store/StoreError.h"
#include "store/recording/RecordingFiles.h"

namespace scoof::store {
    // The files of one instrument's bars of the past, as BarHistoryLayout.h lays them out, found
    // in its directory: a day a file, in the order of their days, which is the order of their bars.
    struct BarHistoryFiles final {
        std::vector<std::filesystem::path> days{};
        // Files of the range still a .part, left out: a day the downloader is fetching, or one
        // it failed to write, which it replaces when it is run again.
        std::vector<std::filesystem::path> incomplete{};
    };

    // The files of `bars` of `instrument` in `directory` of the days `range` asks for, a day
    // being taken as the period starting at its midnight, UTC; anything else in it, a
    // recording's files or other bars' among them, is left alone. Fails if `directory` is not a
    // directory that can be read.
    [[nodiscard]]
    std::expected<BarHistoryFiles, StoreError> find_bar_history(const std::filesystem::path& directory, const InstrumentId& instrument, const BarSpecification& bars,
                                                                const RecordingRange& range = {});
}
