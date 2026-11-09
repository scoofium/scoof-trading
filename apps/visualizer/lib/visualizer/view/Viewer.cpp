#include "visualizer/view/Viewer.h"

#include <array>
#include <cstddef>
#include <format>
#include <string_view>
#include <utility>

#include "ui/app/Wake.h"
#include "ui/layout/DockId.h"
#include "ui/layout/Dockspace.h"
#include "ui/layout/Side.h"
#include "ui/layout/SideDock.h"
#include "ui/layout/StatusBar.h"
#include "ui/style/Colour.h"
#include "ui/widget/Controls.h"
#include "ui/widget/IdScope.h"
#include "ui/widget/Panel.h"
#include "ui/widget/Table.h"
#include "ui/widget/TableColumn.h"
#include "ui/widget/Text.h"
#include "visualizer/bars/BarRequest.h"

namespace scoof::visualizer {
    namespace {
        constexpr ui::Colour ERROR_COLOUR{0.95f, 0.45f, 0.40f, 1.0f};
        // The share of the window the instruments take at first, along its left.
        constexpr float INSTRUMENTS_SHARE = 0.22f;
    }

    Viewer::Viewer(ViewerSettings settings):
        _settings(std::move(settings)) {
        rescan();
    }

    void Viewer::rescan() {
        auto found = store::find_available_bars(_settings.data);
        if (!found) {
            _available.clear();
            _scan_error = VisualizerError{VisualizerErrc::no_data, found.error().detail};
            return;
        }
        _available = std::move(*found);
        _scan_error.reset();
    }

    void Viewer::open(const InstrumentId& instrument, const BarSpecification& bars) {
        // The one shown goes first, its load stopped, before another begins.
        _session.reset();
        // Its load wakes the window as it goes, and once it is done, from its own thread.
        _session.emplace(BarRequest{.data = _settings.data, .instrument = instrument, .bars = bars, .from = _settings.from, .to = _settings.to}, ui::wake);
    }

    bool Viewer::is_shown(const store::AvailableBars& bars) const noexcept {
        return _session && _session->request().instrument == bars.instrument && _session->request().bars == bars.bars;
    }

    std::string Viewer::status() const {
        if (_session) {
            return _session->status();
        }
        if (_scan_error) {
            return _scan_error->detail;
        }
        if (_available.empty()) {
            return std::format("no bars under {}", _settings.data.string());
        }
        // Listed by instrument, so that each one's are together.
        std::size_t instruments = 0;
        for (std::size_t i = 0; i < _available.size(); ++i) {
            instruments += i == 0 || _available[i].instrument != _available[i - 1].instrument ? 1 : 0;
        }
        return std::format("bars of {} instrument{} under {}: choose one on the left", instruments, instruments == 1 ? "" : "s", _settings.data.string());
    }

    std::vector<const store::AvailableBars*> Viewer::listed() const {
        std::vector<const store::AvailableBars*> out;
        for (const store::AvailableBars& bars: _available) {
            // The row as a whole, so that what a word must not be in is in neither column.
            if (_filter.passes(std::format("{} {}", bars.instrument.value(), bars.bars.to_string()))) {
                out.push_back(&bars);
            }
        }
        return out;
    }

    void Viewer::set_filter(const std::string_view typed) {
        _filter.set(typed);
    }

    void Viewer::draw() {
        if (_session) {
            _session->update(); // before the status says what it is
        }
        ui::status_bar([&] {
            const std::string text = status();
            if (_scan_error || (_session && _session->error())) {
                ui::text(ERROR_COLOUR, text);
            } else {
                ui::text(text);
            }
        });
        const ui::DockId dock = ui::dockspace();
        const std::string chart_window = std::format("{}{}", _session ? _session->title() : std::string("Chart"), CHART_ID);
        // Along the left at first, and after as the user leaves them.
        static_cast<void>(ui::dock_side_by_side(dock, INSTRUMENTS_WINDOW, ui::Side::left, INSTRUMENTS_SHARE, chart_window)); // laid out or not, they are drawn
        draw_instruments();
        if (const ui::Panel chart{chart_window}) {
            if (_session) {
                _session->draw();
            } else {
                ui::text_faint("Choose an instrument's bars on the left.");
            }
        }
    }

    void Viewer::draw_instruments() {
        const ui::Panel panel{INSTRUMENTS_WINDOW};
        if (!panel) {
            return;
        }
        if (ui::small_button("Rescan")) {
            rescan();
        }
        ui::same_line();
        static_cast<void>(_filter.draw("filter, as BTC or -SWAP")); // read below, changed or not
        if (_scan_error) {
            ui::text(ERROR_COLOUR, _scan_error->detail);
        } else if (_available.empty()) {
            ui::text_wrapped(std::format("No bars under {0}. Fetch some with: scoof_downloader --out {0}", _settings.data.string()));
        }
        if (_available.empty()) {
            return;
        }
        constexpr std::array COLUMNS{ui::TableColumn{"Instrument", 3.0f}, ui::TableColumn{"Bars", 2.0f}, ui::TableColumn{"Days", 1.0f}};
        // Chosen after the table is through, so that what it lists stays as it was this frame.
        const store::AvailableBars* chosen = nullptr;
        if (ui::Table table{"##bars", COLUMNS}) {
            for (const store::AvailableBars* listed_bars: listed()) {
                const store::AvailableBars& bars = *listed_bars;
                const std::string instrument(bars.instrument.value());
                const std::string spec = bars.bars.to_string();
                table.next_row();
                table.next_cell();
                {
                    const ui::IdScope row{&bars};
                    if (ui::selectable(instrument, is_shown(bars))) {
                        chosen = &bars;
                    }
                    ui::tooltip(std::format("{} {}: {} days, {:%F} to {:%F}", instrument, spec, bars.days, bars.first, bars.last));
                }
                table.next_cell();
                ui::text(spec);
                table.next_cell();
                ui::text(std::format("{}", bars.days));
            }
        }
        if (chosen != nullptr && !is_shown(*chosen)) {
            open(chosen->instrument, chosen->bars);
        }
    }
}
