#pragma once

#include <algorithm>
#include <optional>

#include "ui/plot/candle/CandleColumns.h"

namespace scoof::ui::details {
    // What a CandleChart's axes of value span, of the extremes of the candles shown: the prices
    // above, from a little under the lowest low to a little over the highest high, and the
    // volumes below them, taking `volume_share` of the height (from 0 to 0.9) at their highest.
    struct CandleLimits final {
        double price_low = 0.0;  // the bottom of the price axis, under the volumes
        double price_high = 1.0;
        double labelled_from = 0.0; // the lowest price labelled: below it are the volumes
        double volume_high = 1.0;   // the top of the volume axis, over the price axis's

        // Of `shown`, or of none, for a chart of no candles: prices from 0 to 1.
        [[nodiscard]]
        static CandleLimits of(const std::optional<CandleColumns::Extremes>& shown, const double volume_share) noexcept {
            double low = shown ? shown->low : 0.0;
            double high = shown ? shown->high : 1.0;
            // A range of one price is a price's width either side, so that its candles show.
            if (high == low) {
                low -= 0.5;
                high += 0.5;
            }
            const double share = std::clamp(volume_share, 0.0, 0.9);
            const double margin = (high - low) * 0.05;
            // The prices take the top (1 - share) of the height, over the volumes' share.
            const double prices = high + margin - low;
            const double volume = shown ? shown->volume : 0.0;
            return CandleLimits{
                .price_low = low - prices * share / (1.0 - share),
                .price_high = high + margin,
                .labelled_from = low - margin,
                .volume_high = volume > 0.0 && share > 0.0 ? volume / share : 1.0,
            };
        }
    };
}
