#pragma once

namespace scoof::ui {
    // A candle as a chart draws it: when it opens, in seconds since the epoch, UTC, as ImPlot's
    // time axis takes them, its four prices and its volume, as plain numbers, which a program
    // makes of whatever it shows.
    struct Candle final {
        double time = 0.0;
        double open = 0.0;
        double high = 0.0;
        double low = 0.0;
        double close = 0.0;
        double volume = 0.0;

        friend bool operator==(const Candle&, const Candle&) = default;
    };
}
