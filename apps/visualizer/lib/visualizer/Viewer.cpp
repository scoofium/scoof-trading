#include "visualizer/Viewer.h"

#include <format>
#include <string_view>
#include <utility>

#include <imgui.h>

#include "ui/app/RequestFrame.h"
#include "ui/layout/Dockspace.h"
#include "ui/layout/StatusBar.h"
#include "visualizer/LoadedCandles.h"

namespace scoof::visualizer {
    namespace {
        // A span of seconds as people say it: 1m, 4h, 2d, 1w.
        std::string span_text(const double seconds) {
            const auto whole = static_cast<long long>(seconds);
            if (whole % 604800 == 0) {
                return std::format("{}w", whole / 604800);
            }
            if (whole % 86400 == 0) {
                return std::format("{}d", whole / 86400);
            }
            if (whole % 3600 == 0) {
                return std::format("{}h", whole / 3600);
            }
            if (whole % 60 == 0) {
                return std::format("{}m", whole / 60);
            }
            return std::format("{}s", whole);
        }

        constexpr ImVec4 ERROR_COLOUR{0.95f, 0.45f, 0.40f, 1.0f};
    }

    Viewer::Viewer(BarRequest request):
        _title(std::format("{} {}", request.instrument.value(), request.bars.to_string())),
        _source(std::move(request)) {}

    void Viewer::take_loaded() {
        if (_chart || _error) {
            return;
        }
        auto result = _source.take();
        if (!result) {
            return;
        }
        if (!*result) {
            _error = std::move(result->error());
            return;
        }
        LoadedCandles& loaded = **result;
        _days = loaded.days;
        _refused = loaded.refused;
        _incomplete = loaded.incomplete.size();
        _chart.emplace(_title, std::move(loaded.candles));
    }

    std::string Viewer::status() const {
        if (_error) {
            return std::format("{}: {}", _title, _error->detail);
        }
        if (!_chart) {
            return std::format("{}: loading, {} bars read", _title, _source.bars_read());
        }
        const auto& shown = _chart->shown();
        std::string text = std::format("{}: {} bars of {} days, candles of {} shown, {} of them", _title, _chart->levels().candles().size(), _days,
                                       span_text(shown.candle_span), shown.candles);
        if (_refused > 0) {
            text += std::format(", {} bars left out, of times shown already", _refused);
        }
        if (_incomplete > 0) {
            text += std::format(", {} days still being written left out", _incomplete);
        }
        text += ". F shows all";
        return text;
    }

    void Viewer::draw() {
        take_loaded();
        ui::status_bar([&] {
            const std::string text = status();
            if (_error) {
                ImGui::TextColored(ERROR_COLOUR, "%s", text.c_str());
            } else {
                ImGui::TextUnformatted(text.c_str());
            }
        });
        const ImGuiID dock = ui::dockspace();
        ImGui::SetNextWindowDockID(dock, ImGuiCond_FirstUseEver);
        if (ImGui::Begin(_title.c_str())) {
            if (_chart) {
                _chart->draw();
            } else if (_error) {
                const std::string_view errc = to_string(_error->errc);
                ImGui::TextColored(ERROR_COLOUR, "%.*s", static_cast<int>(errc.size()), errc.data());
                ImGui::TextWrapped("%s", _error->detail.c_str());
            } else {
                ImGui::Text("Loading %s: %llu bars read", _title.c_str(), static_cast<unsigned long long>(_source.bars_read()));
                // The count moves, and the bars come in, with nothing else changing.
                ui::request_frame();
            }
        }
        ImGui::End();
    }
}
