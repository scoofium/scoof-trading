#pragma once

#include <atomic>
#include <cstdint>
#include <expected>
#include <functional>
#include <stop_token>

#include "model/bar/Bar.h"
#include "ui/plot/Candle.h"
#include "visualizer/BarRequest.h"
#include "visualizer/LoadedCandles.h"
#include "visualizer/VisualizerError.h"

namespace scoof::visualizer {
    // `bar`, of a span of time, as a candle: opening a span before it closed, as ts_venue says
    // of a bar of time, its prices and volume as plain numbers, which is all a chart needs of
    // them, and nothing else may take them for.
    [[nodiscard]]
    ui::Candle candle_of(const Bar& bar);

    // How many bars are read between two calls of a load's `progressed`.
    inline constexpr std::uint64_t PROGRESS_EVERY = 50'000;

    // Reads the bars `request` asks for, every day of them in order, as candles: no candle
    // for a bar that is none after those before, which is counted. `bars_read` counts the
    // bars as they are read, for whoever waits for them on another thread, and `progressed`,
    // if given, is called every PROGRESS_EVERY of them, on the thread that reads, so that
    // whoever shows the count knows when to. Fails when there is no file of them, as when the
    // directory is not there, or one cannot be read through, or when `stop` is asked for.
    [[nodiscard]]
    std::expected<LoadedCandles, VisualizerError> load_candles(const BarRequest& request, std::stop_token stop, std::atomic<std::uint64_t>& bars_read,
                                                               const std::function<void()>& progressed = {});
}
