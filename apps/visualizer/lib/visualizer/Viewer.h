#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "ui/plot/CandleChart.h"
#include "visualizer/BarRequest.h"
#include "visualizer/BarSource.h"
#include "visualizer/VisualizerError.h"

namespace scoof::visualizer {
    // What the viewer's window shows, a frame at a time: a status bar of what is shown, and the
    // chart of the bars asked for, docked in the rest, once they are loaded, which goes on
    // behind it; until then, how many have been read; or why none can be shown.
    class Viewer final {
    public:
        explicit Viewer(BarRequest request);

        // Draws a frame: between ImGui's NewFrame() and Render(), as Window::run() calls it.
        void draw();

        // The chart, once the bars are loaded.
        [[nodiscard]]
        const ui::CandleChart* chart() const noexcept {
            return _chart ? &*_chart : nullptr;
        }

        // Why the bars cannot be shown, once that is known.
        [[nodiscard]]
        const std::optional<VisualizerError>& error() const noexcept {
            return _error;
        }

        // What the status bar says.
        [[nodiscard]]
        std::string status() const;

        // The title of the window, and of the chart's: the instrument and its bars.
        [[nodiscard]]
        const std::string& title() const noexcept {
            return _title;
        }

    private:
        // Takes what the load came to, if it is through.
        void take_loaded();

        std::string _title;
        BarSource _source;
        std::optional<ui::CandleChart> _chart{};
        // Of what was loaded, but for the candles, which are the chart's: what the status says.
        std::size_t _days = 0;
        std::uint64_t _refused = 0;
        std::size_t _incomplete = 0;
        std::optional<VisualizerError> _error{};
    };
}
