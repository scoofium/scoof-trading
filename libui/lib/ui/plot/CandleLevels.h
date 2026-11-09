#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <vector>

#include "ui/plot/CandleColumns.h"

namespace scoof::ui {
    // Candles, and the same candles merged into coarser ones, a level of each step of FACTORS,
    // so that a chart draws no more of them than its width has room for, however far it is
    // zoomed out, picking the level of its scale each frame rather than merging what it shows:
    // made once, on any thread, they take a frame no time, and as a level's candles are the
    // same whatever is shown, they do not shift as the chart pans.
    //
    // A merged candle opens at a multiple of its span since the epoch, UTC, its factor times
    // the candles': of minutes, an hour at the hour, and a day at midnight. Its open is the
    // first candle's in it, its close the last's, its high and low the extremes, its volume
    // their sum. Levels stop once one has a candle or none: a chart of all of them needs no
    // coarser one.
    class CandleLevels final {
    public:
        // What the candles are merged by: steps that make whole spans of time of minutes.
        static constexpr std::array<std::size_t, 16> FACTORS{1, 2, 5, 10, 15, 30, 60, 120, 240, 480, 720, 1440, 2880, 10080, 20160, 40320};

        explicit CandleLevels(CandleColumns candles);

        // The candles as given, the first level.
        [[nodiscard]]
        const CandleColumns& candles() const noexcept {
            return _levels.front();
        }

        // Each level, from the finest, the candles as given, to the coarsest.
        [[nodiscard]]
        std::span<const CandleColumns> levels() const noexcept {
            return _levels;
        }

        // The finest level whose candles are each at least `min_pixels` wide on a chart of
        // `seconds_per_pixel`; the coarsest if none is.
        [[nodiscard]]
        const CandleColumns& level_for(double seconds_per_pixel, double min_pixels) const noexcept;

        // `candles` merged into candles of `factor` times their span.
        [[nodiscard]]
        static CandleColumns merge(const CandleColumns& candles, std::size_t factor);

    private:
        std::vector<CandleColumns> _levels;
    };
}
