#pragma once

#include <chrono>
#include <filesystem>
#include <optional>

#include "model/bar/BarSpecification.h"
#include "model/domain/InstrumentId.h"

namespace scoof::visualizer {
    // The bars to show: of an instrument, as the downloader keeps them under `data`, a file a
    // day (store/recording/BarHistoryLayout.h), of the days from `from` to `to`, both whole
    // days, UTC, every day there is where one is not given.
    struct BarRequest final {
        std::filesystem::path data;
        InstrumentId instrument;
        BarSpecification bars; // of a span of time: the downloader's are
        std::optional<std::chrono::sys_days> from{};
        std::optional<std::chrono::sys_days> to{};
    };
}
