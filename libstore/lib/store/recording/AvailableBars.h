#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <vector>

#include "model/bar/BarSpecification.h"
#include "model/domain/InstrumentId.h"
#include "store/StoreError.h"

namespace scoof::store {
    // Bars of the past of one instrument, of one specification, as the downloader keeps them
    // under a root (BarHistoryLayout.h): how many days of them, and the first and the last.
    struct AvailableBars final {
        InstrumentId instrument;
        BarSpecification bars;
        std::size_t days = 0;
        std::chrono::sys_days first{};
        std::chrono::sys_days last{};
    };

    // Every instrument's bars under `root`, a directory of each instrument's, by the names of
    // their files: of each directory named by an instrument id, the bars of each specification
    // with a day's file there, a .part not counted, as find_bar_history() would read them. In
    // the order of their instruments' ids, and of their specifications' names. What else is
    // there, a recording's files among them, is left alone. Fails if `root` is not a directory
    // that can be read.
    [[nodiscard]]
    std::expected<std::vector<AvailableBars>, StoreError> find_available_bars(const std::filesystem::path& root);
}
