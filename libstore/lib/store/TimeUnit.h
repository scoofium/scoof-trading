#pragma once

#include <cstdint>

namespace scoof::store {
    // The unit of a timestamp column stored as plain integers. A column of Parquet's TIMESTAMP
    // type carries its own unit, and this is not used for it.
    enum class TimeUnit: std::uint8_t {
        seconds,
        milliseconds,
        microseconds,
        nanoseconds,
    };
}
