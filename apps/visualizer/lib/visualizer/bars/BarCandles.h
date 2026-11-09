#pragma once

#include <expected>
#include <stop_token>

#include "model/bar/Bar.h"
#include "ui/plot/candle/Candle.h"
#include "visualizer/bars/BarRequest.h"
#include "visualizer/bars/LoadedCandles.h"
#include "visualizer/load/LoadProgress.h"
#include "visualizer/VisualizerError.h"

namespace scoof::visualizer {
    // `bar`, of a span of time, as a candle: opening a span before it closed, as ts_venue says
    // of a bar of time, its prices and volume as plain numbers, which is all a chart needs of
    // them, and nothing else may take them for.
    [[nodiscard]]
    ui::Candle candle_of(const Bar& bar);

    // Reads the bars `request` asks for, every day of them in order, as candles: no candle
    // for a bar that is none after those before, which is counted. Each bar read is added to
    // `progress`, for whoever waits for them on another thread. Fails when there is no file
    // of them, as when the directory is not there, or one cannot be read through, or when
    // `stop` is asked for: a BackgroundLoad's.
    [[nodiscard]]
    std::expected<LoadedCandles, VisualizerError> load_candles(const BarRequest& request, std::stop_token stop, LoadProgress& progress);
}
