#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "model/bar/BarSpecification.h"
#include "model/domain/InstrumentId.h"
#include "store/recording/AvailableBars.h"
#include "ui/widget/TextFilter.h"
#include "visualizer/view/ChartSession.h"
#include "visualizer/VisualizerError.h"
#include "visualizer/view/ViewerSettings.h"

namespace scoof::visualizer {
    // What the viewer's window shows, a frame at a time: a status bar, the instruments whose
    // bars are under the data directory in a panel along its left, filtered by what is typed,
    // and the chart of the bars chosen among them, docked in the rest, loaded behind it.
    // Choosing others replaces them, and stops their load if it is not through.
    class Viewer final {
    public:
        // The windows' names, which the layout keeps their places by: the chart's the same
        // whatever it shows, its title before "###" (as ui::Panel names a window).
        static constexpr const char* INSTRUMENTS_WINDOW = "Instruments";
        static constexpr const char* CHART_ID = "###chart";

        // Lists what is under `settings.data`, showing none of it until one is chosen.
        explicit Viewer(ViewerSettings settings);

        // Shows the bars of `instrument` of `bars`, whether listed or not.
        void open(const InstrumentId& instrument, const BarSpecification& bars);

        // Lists again what is under the data directory, as after a download.
        void rescan();

        // Draws a frame, as Window::run() calls for one.
        void draw();

        [[nodiscard]]
        const std::vector<store::AvailableBars>& available() const noexcept {
            return _available;
        }

        // What the panel lists of available(): what passes the filter, in its order.
        [[nodiscard]]
        std::vector<const store::AvailableBars*> listed() const;

        // What is typed in the panel's filter, as if typed there: words of which a row of the
        // instrument and its bars must hold one, each but those of a leading '-', which it must
        // hold none of, as "BTC,ETH" or "-SWAP".
        void set_filter(std::string_view typed);

        // Why nothing could be listed, as when there is no data directory.
        [[nodiscard]]
        const std::optional<VisualizerError>& scan_error() const noexcept {
            return _scan_error;
        }

        // What is shown, once something is chosen.
        [[nodiscard]]
        const ChartSession* session() const noexcept {
            return _session ? &*_session : nullptr;
        }

        // What the status bar says.
        [[nodiscard]]
        std::string status() const;

    private:
        void draw_instruments();

        // Whether `bars` are those shown.
        [[nodiscard]]
        bool is_shown(const store::AvailableBars& bars) const noexcept;

        ViewerSettings _settings;
        std::vector<store::AvailableBars> _available;
        std::optional<VisualizerError> _scan_error{};
        std::optional<ChartSession> _session{};
        ui::TextFilter _filter;
    };
}
