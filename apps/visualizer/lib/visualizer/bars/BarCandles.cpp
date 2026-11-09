#include "visualizer/bars/BarCandles.h"

#include <chrono>
#include <format>
#include <functional>
#include <utility>

#include "model/bar/BarType.h"
#include "store/columns/BarColumns.h"
#include "store/reader/BarReader.h"
#include "store/reader/ChainedReader.h"
#include "store/recording/BarHistoryFiles.h"
#include "store/recording/BarHistoryLayout.h"
#include "store/recording/RecordingLayout.h"
#include "tools/decimal/FixedDouble.h"

namespace scoof::visualizer {
    namespace {
        double seconds_of(const std::chrono::milliseconds since_epoch) {
            return std::chrono::duration<double>(since_epoch).count();
        }
    }

    ui::Candle candle_of(const Bar& bar) {
        const auto opened = bar.ts_venue().since_epoch() - bar.bar_type().spec().interval();
        return ui::Candle{
            .time = seconds_of(opened),
            .open = to_double(bar.open()),
            .high = to_double(bar.high()),
            .low = to_double(bar.low()),
            .close = to_double(bar.close()),
            .volume = to_double(bar.volume()),
        };
    }

    std::expected<LoadedCandles, VisualizerError> load_candles(const BarRequest& request, const std::stop_token stop, LoadProgress& progress) {
        const auto directory = store::recording_directory(request.data, request.instrument);
        store::RecordingRange range;
        if (request.from) {
            range.from = *request.from;
        }
        if (request.to) {
            range.until = *request.to + std::chrono::days(1);
        }
        const auto files = store::find_bar_history(directory, request.instrument, request.bars, range);
        if (!files) {
            return std::unexpected(VisualizerError{VisualizerErrc::no_data, files.error().detail});
        }
        if (files->days.empty()) {
            return std::unexpected(VisualizerError{
                VisualizerErrc::no_data, std::format("no {}_<day>_00.parquet in {} of the days asked for", store::bar_history_name(request.instrument, request.bars), directory.string())});
        }

        // The downloader's bars are the venue's: of an external source.
        const BarType type(request.instrument, request.bars);
        auto reader = store::ChainedReader<store::BarReader, store::BarColumns, std::reference_wrapper<const BarType>>::open(files->days, {}, std::cref(type));
        if (!reader) {
            return std::unexpected(VisualizerError{VisualizerErrc::read_failed, reader.error().detail});
        }
        LoadedCandles loaded{
            .candles = ui::CandleColumns(seconds_of(request.bars.interval())),
            .days = files->days.size(),
            .incomplete = files->incomplete,
        };
        while (const auto bar = reader->next()) {
            if (stop.stop_requested()) {
                return std::unexpected(VisualizerError{VisualizerErrc::cancelled, "stopped"});
            }
            if (!loaded.candles.add(candle_of(*bar))) {
                ++loaded.refused;
            }
            progress.add();
        }
        if (reader->error()) {
            return std::unexpected(VisualizerError{VisualizerErrc::read_failed, reader->error()->detail});
        }
        return loaded;
    }
}
