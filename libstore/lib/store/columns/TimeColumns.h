#pragma once

#include <optional>
#include <string>

#include "store/columns/TimeUnit.h"

namespace scoof::store {
    // Timestamps: of the event at the venue, and of its arrival, which defaults to the event's,
    // each with the unit of its integers, as files mix them: an exchange's in milliseconds, the
    // recorder's own clock in nanoseconds. Times are kept in milliseconds, so finer ones are
    // truncated toward the past.
    struct TimeColumns final {
        std::string ts_venue = "ts_venue";
        TimeUnit ts_venue_unit = TimeUnit::milliseconds;
        std::optional<std::string> ts_local;
        TimeUnit ts_local_unit = TimeUnit::milliseconds;
    };
}
