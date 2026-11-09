#include "visualizer/Viewer.h"

#include <cfloat>
#include <cstddef>
#include <format>
#include <utility>

#include "ui/layout/Dockspace.h"
#include "ui/layout/SideDock.h"
#include "ui/layout/StatusBar.h"
#include "visualizer/BarRequest.h"

namespace scoof::visualizer {
    namespace {
        constexpr ImVec4 ERROR_COLOUR{0.95f, 0.45f, 0.40f, 1.0f};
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
        _session.emplace(BarRequest{.data = _settings.data, .instrument = instrument, .bars = bars, .from = _settings.from, .to = _settings.to});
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

    void Viewer::draw() {
        ui::status_bar([&] {
            const std::string text = status();
            if (_scan_error || (_session && _session->error())) {
                ImGui::TextColored(ERROR_COLOUR, "%s", text.c_str());
            } else {
                ImGui::TextUnformatted(text.c_str());
            }
        });
        const ImGuiID dock = ui::dockspace();
        const std::string chart_window = std::format("{}{}", _session ? _session->title() : std::string("Chart"), CHART_ID);
        // Along the left at first, and after as the user leaves them.
        static_cast<void>(ui::dock_side_by_side(dock, INSTRUMENTS_WINDOW, ImGuiDir_Left, INSTRUMENTS_SHARE, chart_window.c_str())); // laid out or not, they are drawn
        draw_instruments();
        if (ImGui::Begin(chart_window.c_str())) {
            if (_session) {
                _session->draw();
            } else {
                ImGui::TextDisabled("Choose an instrument's bars on the left.");
            }
        }
        ImGui::End();
    }

    void Viewer::draw_instruments() {
        if (!ImGui::Begin(INSTRUMENTS_WINDOW)) {
            ImGui::End();
            return;
        }
        if (ImGui::SmallButton("Rescan")) {
            rescan();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN); // the rest of the line
        static_cast<void>(_filter.DrawWithHint("##filter", "filter, as BTC or -SWAP")); // the filter is read below, changed or not
        if (_scan_error) {
            ImGui::TextColored(ERROR_COLOUR, "%s", _scan_error->detail.c_str());
        } else if (_available.empty()) {
            ImGui::TextWrapped("No bars under %s. Fetch some with: scoof_downloader --out %s", _settings.data.string().c_str(), _settings.data.string().c_str());
        }
        constexpr ImGuiTableFlags TABLE = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV;
        if (!_available.empty() && ImGui::BeginTable("##bars", 3, TABLE)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Instrument", ImGuiTableColumnFlags_WidthStretch, 3.0f);
            ImGui::TableSetupColumn("Bars", ImGuiTableColumnFlags_WidthStretch, 2.0f);
            ImGui::TableSetupColumn("Days", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableHeadersRow();
            // Chosen after the table is through, so that what it lists stays as it was this frame.
            const store::AvailableBars* chosen = nullptr;
            for (const store::AvailableBars& bars: _available) {
                const std::string instrument(bars.instrument.value());
                const std::string spec = bars.bars.to_string();
                if (!_filter.PassFilter(instrument.c_str()) && !_filter.PassFilter(spec.c_str())) {
                    continue;
                }
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(&bars);
                if (ImGui::Selectable(instrument.c_str(), is_shown(bars), ImGuiSelectableFlags_SpanAllColumns)) {
                    chosen = &bars;
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s %s: %zu days, %s to %s", instrument.c_str(), spec.c_str(), bars.days, std::format("{:%F}", bars.first).c_str(),
                                      std::format("{:%F}", bars.last).c_str());
                }
                ImGui::PopID();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(spec.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%zu", bars.days);
            }
            ImGui::EndTable();
            if (chosen != nullptr && !is_shown(*chosen)) {
                open(chosen->instrument, chosen->bars);
            }
        }
        ImGui::End();
    }
}
