#pragma once

#include <vector>

#include "ui/plot/time/TimeTick.h"

namespace scoof::ui {
    // The ticks of a time axis over [from, to], in seconds since the epoch, UTC, at the finest
    // step of the ladder whose ticks are `min_spacing` seconds apart or more, so that their
    // labels have room: minutes and hours within a day, at multiples of the step from
    // midnight; days, from the 1st of each month; months, from January; years.
    //
    // Labelled as trading charts are, so that a tick says what is new at it, with months by
    // their names, which no locale reads otherwise: within a day "21:30", but midnight its
    // date, "Nov 8"; of days the day, "8", but the 1st its month, "Nov"; of months the month;
    // and January 1st, at whatever step, its year, "2027". The widest is a date, as "Sep 28".
    //
    // ImPlot's own ticks of time, of ImPlotScale_Time, say "--11-08" for a day in ISO 8601 and
    // "11/8" otherwise, and cannot be told another format.
    [[nodiscard]]
    std::vector<TimeTick> time_ticks(double from, double to, double min_spacing);
}
