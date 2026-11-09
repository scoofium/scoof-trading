#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <vector>

#include "ui/plot/candle/CandleColumns.h"

namespace scoof::ui {
    // Candles, and the same candles merged into coarser ones, a level of each span of
    // level_spans(), so that a chart draws no more of them than its width has room for, however
    // far it is zoomed out, picking the level of its scale each frame rather than merging what
    // it shows: made once, on any thread, they take a frame no time, and as a level's candles
    // are the same whatever is shown, they do not shift as the chart pans.
    //
    // A merged candle opens at a multiple of its span from the epoch, UTC, so that an hour's is
    // at the hour and a day's at midnight, but for one of weeks, from a Monday, the epoch's
    // being a Thursday. Its open is the first candle's in it, its close the last's, its high
    // and low the extremes, its volume their sum. Levels stop once one has a candle or none: a
    // chart of all of them needs no coarser one.
    class CandleLevels final {
    public:
        // The spans candles are merged into, in seconds: those a reader counts time in, from a
        // minute to four weeks.
        static constexpr std::array<double, 16> SPANS{
            60, 120, 300, 600, 900, 1800,                  // minutes
            3600, 7200, 14400, 21600, 43200,               // hours
            86400, 172800,                                 // days
            604800, 1209600, 2419200,                      // weeks
        };

        // The span of a week, whose multiples are counted from a Monday.
        static constexpr double WEEK = 604800;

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

        // The spans of the levels above candles of `span`: those of SPANS that are whole
        // multiples of it, so that a merged candle is of whole candles, with doublings of the
        // one before put where the next is more than ten times it, as of candles of an odd
        // span that few of SPANS are multiples of, so that no level is far finer than the next.
        [[nodiscard]]
        static std::vector<double> level_spans(double span);

        // `candles` merged into candles of `span`, a whole multiple of theirs.
        [[nodiscard]]
        static CandleColumns merge(const CandleColumns& candles, double span);

    private:
        std::vector<CandleColumns> _levels;
    };
}
