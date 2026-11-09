#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>

#include <imgui.h>

#include "ui/plot/Candle.h"
#include "ui/plot/CandleChartStyle.h"
#include "ui/plot/CandleColumns.h"
#include "ui/plot/CandleLevels.h"

namespace scoof::ui {
    // A chart of candles over a time axis, UTC, with their volumes as bars along its bottom, of
    // the same plot, so that a candle and its volume line up, and the prices on the right.
    //
    // It is panned and zoomed in time by the mouse, as ImPlot's plots are, and fitted to all of
    // the candles by a double click; the prices follow what is shown, from the lowest low to
    // the highest high, leaving the bottom to the volumes. A key, F unless its style says
    // another, fits it to all of them too. However far it is zoomed out it draws
    // no more candles than it has room for, those of the level of CandleLevels of its scale, so
    // that years of minutes cost a frame what a few hundred do. Hovered, it shows the candle
    // under the mouse, with the time it opened.
    class CandleChart final {
    public:
        // What the last frame showed.
        struct Shown final {
            double from = 0.0; // the range of time shown, in seconds since the epoch
            double to = 0.0;
            double candle_span = 0.0;   // the span of the candles drawn, of their level
            std::size_t candles = 0;    // how many were drawn
            double low = 0.0;           // the prices shown
            double high = 0.0;
        };

        // A chart of `candles`, `id` telling it from other ImGui items in the same window.
        CandleChart(std::string id, CandleColumns candles, CandleChartStyle style = {});

        // Draws it, of `size`, or of what is left of the window's width or height where a
        // dimension is zero or less.
        void draw(ImVec2 size = {-1.0f, -1.0f});

        // Shows [from, to) from the next frame on, in seconds since the epoch.
        void show(double from, double to) noexcept;
        // Shows all of the candles from the next frame on.
        void show_all() noexcept;

        [[nodiscard]]
        const Shown& shown() const noexcept {
            return _shown;
        }

        // The candle under the mouse in the last frame, of the level drawn.
        [[nodiscard]]
        const std::optional<Candle>& hovered() const noexcept {
            return _hovered;
        }

        [[nodiscard]]
        const CandleLevels& levels() const noexcept {
            return _levels;
        }

    private:
        // The level of candles drawn of `width` pixels, and those of it in the range shown.
        [[nodiscard]]
        std::pair<const CandleColumns*, CandleColumns::Range> visible(float width) const noexcept;

        // Whether the fit key was pressed for this chart in this frame.
        [[nodiscard]]
        bool fit_key_pressed() const;

        // The time axis's ticks, of time_ticks(), between BeginPlot() and the plot's first item.
        void setup_time_ticks() const;
        void draw_candles(const CandleColumns& level, CandleColumns::Range range) const;
        void draw_tooltip(const Candle& candle) const;

        std::string _id;
        CandleLevels _levels;
        CandleChartStyle _style;
        // The range of time shown, which ImPlot reads before each frame and writes after it,
        // as the plot is panned and zoomed: an axis linked to them.
        double _from = 0.0;
        double _to = 1.0;
        float _width = 0.0f; // of the plot, in the last frame, for the level of the next
        double _label_from = 0.0; // the lowest price labelled, which ImPlot's formatter is given
        Shown _shown{};
        std::optional<Candle> _hovered{};
    };
}
