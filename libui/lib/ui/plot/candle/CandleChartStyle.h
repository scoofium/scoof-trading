#pragma once

#include <cstddef>

#include "ui/input/Key.h"
#include "ui/style/Colour.h"

namespace scoof::ui {
    // How a CandleChart looks, and the key it takes.
    struct CandleChartStyle final {
        Colour up{0.16f, 0.73f, 0.45f, 1.0f};   // of a candle that closed at or above its open
        Colour down{0.92f, 0.30f, 0.30f, 1.0f}; // of one that closed below
        float volume_alpha = 0.35f;            // the volume bars', of the candles' colours
        // The share of the plot's height the volume bars take at their highest, at its bottom,
        // under the candles.
        double volume_share = 0.2;
        // The narrowest a candle is drawn, in pixels: zoomed out further, coarser candles are.
        double min_candle_pixels = 4.0;
        // Of its span, how much of a candle its body takes, the rest a gap to the next.
        double body_share = 0.7;
        // The candles shown at first: the last ones.
        std::size_t initial_candles = 300;
        // Shows all of the candles, as a double click does, while the chart's window is
        // hovered or focused and no text is being typed; Key::none for no key.
        Key fit_key = Key::f;
    };
}
