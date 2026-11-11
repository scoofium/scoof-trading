#pragma once

#include <cstdint>

namespace scoof::store {
    // How a CSV dump writes the values of TIMESTAMP columns.
    enum class CsvTimes: std::uint8_t {
        // As ISO 8601, to the column's own unit: "2026-11-01T10:00:00.250Z", with the "Z" of
        // UTC where the column is of an instant, as every column libstore writes is; without it
        // for a column of no time zone, which says nothing of where its times were.
        iso,
        // As milliseconds since the epoch, earlier where a finer unit falls between two: the
        // times libstore reads, as its records hold them.
        epoch_ms,
    };
}
