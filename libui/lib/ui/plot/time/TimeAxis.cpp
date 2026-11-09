#include "ui/plot/time/TimeAxis.h"

#include <algorithm>
#include <vector>

#include <implot.h>

#include "ui/plot/time/TimeTick.h"
#include "ui/plot/time/TimeTicks.h"

namespace scoof::ui {
    TimeAxis::TimeAxis(const double from, const double to) noexcept {
        show(from, to);
    }

    void TimeAxis::show(const double from, const double to) noexcept {
        if (from < to) {
            _from = from;
            _to = to;
        }
    }

    double TimeAxis::seconds_per_pixel(const float width) const noexcept {
        const float pixels = _width > 0.0f ? _width : width;
        return (_to - _from) / std::max(1.0, static_cast<double>(pixels));
    }

    void TimeAxis::setup() {
        ImPlot::SetupAxis(ImAxis_X1, nullptr, ImPlotAxisFlags_None);
        // Of time still, for how ImPlot shows the mouse's place, but the ticks are ours: its
        // own cannot be told a format, and in ISO 8601 write a day as "--11-05".
        ImPlot::SetupAxisScale(ImAxis_X1, ImPlotScale_Time);
        ImPlot::SetupAxisLinks(ImAxis_X1, &_from, &_to);
        // Labels as wide as the widest, a date, with as much again between them.
        const double label = ImGui::CalcTextSize("Sep 28").x * 2.0;
        const std::vector<TimeTick> ticks = time_ticks(_from, _to, label * seconds_per_pixel(0.0f));
        std::vector<double> times;
        std::vector<const char*> labels;
        times.reserve(ticks.size());
        labels.reserve(ticks.size());
        for (const TimeTick& tick: ticks) {
            times.push_back(tick.time);
            labels.push_back(tick.label.c_str());
        }
        // ImPlot copies the labels; none at all is no ticks rather than its own.
        ImPlot::SetupAxisTicks(ImAxis_X1, times.data(), static_cast<int>(times.size()), labels.data());
    }

    void TimeAxis::measure() {
        _width = ImPlot::GetPlotSize().x;
    }
}
