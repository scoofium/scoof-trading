#pragma once

#include <cstdint>

namespace scoof::collector {
    // What a MarketCollector has done, for monitoring.
    struct MarketCollectorStats final {
        std::uint64_t recorded = 0;   // items queued to be written
        std::uint64_t unrecorded = 0; // items of an instrument, or of data, not added: not written
        std::uint64_t dropped = 0;    // items the queue had no room for
        std::uint64_t written = 0;    // items written to their files
        std::uint64_t failed = 0;     // items, and closings of files, that failed
    };
}
