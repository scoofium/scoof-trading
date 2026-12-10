#pragma once

#include <cstddef>

namespace scoof::adapter {
    // What a load added to the registries.
    struct InstrumentLoadSummary final {
        std::size_t loaded = 0;  // instruments added or updated
        std::size_t skipped = 0; // listed but not converted: dated futures, options, closed, or invalid ones
    };
}
