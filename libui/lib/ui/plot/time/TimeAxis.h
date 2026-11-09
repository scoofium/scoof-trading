#pragma once

namespace scoof::ui {
    // The axis of time of a chart of libui's, UTC, in seconds since the epoch: the range it
    // shows, which the mouse pans and zooms, as ImPlot reads it before a frame and writes it
    // after, and its ticks, of time_ticks(). What a chart draws of a range, and how finely,
    // comes of the range and seconds_per_pixel(), of the frame before: the chart knows its
    // width only once it is drawn.
    //
    // A chart's own, until charts of the same span of time, as a book's beside its trades',
    // share one.
    class TimeAxis final {
    public:
        TimeAxis() = default;
        TimeAxis(double from, double to) noexcept;

        // Shows [from, to) from the next frame on; nothing of a range of no time.
        void show(double from, double to) noexcept;

        [[nodiscard]]
        double from() const noexcept {
            return _from;
        }

        [[nodiscard]]
        double to() const noexcept {
            return _to;
        }

        // The time a pixel of the plot spans, of its width in the frame before, or of
        // `width` until it has been drawn.
        [[nodiscard]]
        double seconds_per_pixel(float width) const noexcept;

        // Sets up ImPlot's x axis of the plot begun as this axis: linked to the range, with
        // its ticks; between ImPlot::BeginPlot() and the plot's first item.
        void setup();

        // Of the plot drawn, once it is set up: its width, for the next frame.
        void measure();

    private:
        double _from = 0.0;
        double _to = 1.0;
        float _width = 0.0f; // of the plot in the frame before; none before the first
    };
}
