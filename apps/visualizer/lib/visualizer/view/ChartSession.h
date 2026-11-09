#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "ui/plot/candle/CandleChart.h"
#include "visualizer/bars/BarRequest.h"
#include "visualizer/bars/LoadedCandles.h"
#include "visualizer/load/BackgroundLoad.h"
#include "visualizer/VisualizerError.h"

namespace scoof::visualizer {
    // The bars of one BarRequest in the viewer: loaded behind it, then charted; until then, how
    // many have been read; or why none can be shown. `notify` is the load's (BackgroundLoad):
    // of it going on, and done, on its thread.
    class ChartSession final {
    public:
        explicit ChartSession(BarRequest request, std::function<void()> notify = {});

        // Takes what the load came to, once it is through: each frame, whether the chart is
        // drawn or not, as behind another tab, so that what is said of it is so.
        void update();

        // Draws the chart, or what stands for it, in the window begun for it, in a frame.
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

        // What the status bar says of it.
        [[nodiscard]]
        std::string status() const;

        // The instrument and its bars.
        [[nodiscard]]
        const std::string& title() const noexcept {
            return _title;
        }

        [[nodiscard]]
        const BarRequest& request() const noexcept {
            return _request;
        }

    private:
        BarRequest _request;
        std::string _title;
        BackgroundLoad<LoadedCandles> _load;
        std::optional<ui::CandleChart> _chart{};
        std::optional<VisualizerError> _error{};
        // Of what was loaded, but for the candles, which are the chart's: what the status says.
        std::size_t _days = 0;
        std::uint64_t _refused = 0;
        std::size_t _incomplete = 0;
    };
}
