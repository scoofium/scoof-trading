#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "ui/plot/candle/CandleColumns.h"

namespace scoof::visualizer {
    // The bars of a BarRequest, as the chart takes them.
    struct LoadedCandles final {
        ui::CandleColumns candles;
        std::size_t days = 0; // the files they were read from, a day each
        // Days still a .part, left out: being downloaded, or cut short.
        std::vector<std::filesystem::path> incomplete{};
        // Bars that were no candle after those before: of a time already shown, as a day's
        // second file would give.
        std::uint64_t refused = 0;
    };
}
