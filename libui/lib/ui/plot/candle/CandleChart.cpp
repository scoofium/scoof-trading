#include "ui/plot/candle/CandleChart.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <utility>

#include <implot.h>
#include <implot_internal.h>

#include "ui/details/ImGuiTypes.h"
#include "ui/plot/candle/details/CandleLimits.h"

namespace scoof::ui {
    namespace {
        // A candle's time as UTC, to the second, as a tooltip shows it.
        std::string time_text(const double seconds) {
            const std::chrono::sys_seconds at{std::chrono::seconds(static_cast<long long>(std::floor(seconds)))};
            return std::format("{:%Y-%m-%d %H:%M:%S} UTC", at);
        }

        // A price of the axis, but none below the lowest shown, `low`, where the volumes are.
        int price_label(const double value, char* buffer, const int size, void* low) {
            if (value < *static_cast<const double*>(low)) {
                if (size > 0) {
                    buffer[0] = '\0';
                }
                return 0;
            }
            return ImFormatString(buffer, static_cast<std::size_t>(size), "%.10g", value);
        }

        ImU32 colour(const Colour& of, const float alpha) {
            return ImGui::GetColorU32(ImVec4(of.red, of.green, of.blue, of.alpha * alpha));
        }
    }

    CandleChart::CandleChart(std::string id, CandleColumns candles, CandleChartStyle style):
        _id(std::move(id)),
        _levels(std::move(candles)),
        _style(style) {
        const CandleColumns& all = _levels.candles();
        if (all.empty()) {
            return;
        }
        const std::size_t shown = std::min(std::max<std::size_t>(_style.initial_candles, 1), all.size());
        _axis.show(all.time()[all.size() - shown], all.time().back() + all.span());
    }

    void CandleChart::show(const double from, const double to) noexcept {
        _axis.show(from, to);
    }

    void CandleChart::show_all() noexcept {
        const CandleColumns& all = _levels.candles();
        if (!all.empty()) {
            show(all.time().front(), all.time().back() + all.span());
        }
    }

    bool CandleChart::fit_key_pressed() const {
        if (_style.fit_key == Key::none || ImGui::GetIO().WantTextInput) {
            return false;
        }
        // Of the window the chart is in, as it is about to be drawn: hovered, so that it needs
        // no click first, or focused.
        const bool ours = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows) || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        return ours && ImGui::IsKeyPressed(details::to_imgui(_style.fit_key), false);
    }

    void CandleChart::draw(const Size size) {
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const ImVec2 extent{size.width > 0.0f ? size.width : available.x, size.height > 0.0f ? size.height : available.y};
        // Before the range shown is read, so that this frame shows all.
        if (fit_key_pressed()) {
            show_all();
        }
        // The level and the candles of the range shown: of the frame before, as ImPlot left
        // it, or as show() set it.
        const CandleColumns& level = _levels.level_for(_axis.seconds_per_pixel(extent.x), _style.min_candle_pixels);
        const CandleColumns::Range range = level.overlapping(_axis.from(), _axis.to());
        const auto extremes = level.extremes(range);
        const details::CandleLimits limits = details::CandleLimits::of(extremes, _style.volume_share);

        _hovered.reset();
        _shown = Shown{
            .from = _axis.from(),
            .to = _axis.to(),
            .candle_span = level.span(),
            .candles = range.size(),
            .low = extremes ? extremes->low : 0.0,
            .high = extremes ? extremes->high : 0.0,
        };
        if (!ImPlot::BeginPlot(_id.c_str(), extent, ImPlotFlags_NoTitle | ImPlotFlags_NoLegend | ImPlotFlags_Crosshairs)) {
            return;
        }
        _axis.setup();
        // The prices follow the time shown, so are locked against the mouse, which zooms in time.
        ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_Opposite | ImPlotAxisFlags_Lock);
        ImPlot::SetupAxisLimits(ImAxis_Y1, limits.price_low, limits.price_high, ImPlotCond_Always);
        _labelled_from = limits.labelled_from;
        ImPlot::SetupAxisFormat(ImAxis_Y1, price_label, &_labelled_from);
        ImPlot::SetupAxis(ImAxis_Y2, nullptr, ImPlotAxisFlags_NoDecorations | ImPlotAxisFlags_Lock);
        ImPlot::SetupAxisLimits(ImAxis_Y2, 0.0, limits.volume_high, ImPlotCond_Always);

        _axis.measure();
        draw_candles(level, range);
        if (ImPlot::IsPlotHovered()) {
            const ImPlotPoint mouse = ImPlot::GetPlotMousePos(ImAxis_X1, ImAxis_Y1);
            if (const auto index = level.holding(mouse.x)) {
                _hovered = level.at(*index);
                draw_tooltip(*_hovered);
            }
        }
        ImPlot::EndPlot();
    }

    void CandleChart::draw_candles(const CandleColumns& level, const CandleColumns::Range range) const {
        // An item, so that a double click fits the plot to all of the candles: the coarsest
        // level's span the same time as the finest's, with the fewest points to fit.
        ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
        if (!ImPlot::BeginItem("candles")) {
            return;
        }
        if (ImPlot::FitThisFrame()) {
            const CandleColumns& all = _levels.levels().back();
            if (!all.empty()) {
                ImPlot::FitPointX(all.time().front());
                ImPlot::FitPointX(all.time().back() + all.span());
            }
        }
        ImDrawList& draw_list = *ImPlot::GetPlotDrawList();
        const double span = level.span();
        const double gap = span * (1.0 - std::clamp(_style.body_share, 0.0, 1.0)) / 2.0;
        const bool volumes = _style.volume_share > 0.0;
        for (std::size_t i = range.begin; i < range.end; ++i) {
            const double time = level.time()[i];
            const bool up = level.close()[i] >= level.open()[i];
            const Colour& of = up ? _style.up : _style.down;
            // In pixels; the body at least one wide and high, so that a flat candle still shows.
            const float left = ImPlot::PlotToPixels(time + gap, 0.0, ImAxis_X1, ImAxis_Y1).x;
            const float right = std::max(left + 1.0f, ImPlot::PlotToPixels(time + span - gap, 0.0, ImAxis_X1, ImAxis_Y1).x);
            const float middle = std::floor(ImPlot::PlotToPixels(time + span / 2.0, 0.0, ImAxis_X1, ImAxis_Y1).x) + 0.5f;
            const float top = ImPlot::PlotToPixels(time, std::max(level.open()[i], level.close()[i]), ImAxis_X1, ImAxis_Y1).y;
            const float bottom = std::max(top + 1.0f, ImPlot::PlotToPixels(time, std::min(level.open()[i], level.close()[i]), ImAxis_X1, ImAxis_Y1).y);
            const float wick_top = ImPlot::PlotToPixels(time, level.high()[i], ImAxis_X1, ImAxis_Y1).y;
            const float wick_bottom = ImPlot::PlotToPixels(time, level.low()[i], ImAxis_X1, ImAxis_Y1).y;
            const float volume_top = ImPlot::PlotToPixels(time, level.volume()[i], ImAxis_X1, ImAxis_Y2).y;
            const float volume_bottom = ImPlot::PlotToPixels(time, 0.0, ImAxis_X1, ImAxis_Y2).y;

            if (volumes) {
                draw_list.AddRectFilled({left, volume_top}, {right, volume_bottom}, colour(of, _style.volume_alpha));
            }
            draw_list.AddLine({middle, wick_top}, {middle, wick_bottom}, colour(of, 1.0f));
            draw_list.AddRectFilled({left, top}, {right, bottom}, colour(of, 1.0f));
        }
        ImPlot::EndItem();
    }

    void CandleChart::draw_tooltip(const Candle& candle) const {
        if (!ImGui::BeginTooltip()) {
            return;
        }
        ImGui::TextUnformatted(time_text(candle.time).c_str());
        ImGui::Text("O %.10g  H %.10g", candle.open, candle.high);
        ImGui::Text("L %.10g  C %.10g", candle.low, candle.close);
        ImGui::Text("V %.10g", candle.volume);
        ImGui::EndTooltip();
    }
}
