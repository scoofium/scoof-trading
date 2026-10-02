#pragma once

#include <cstddef>

namespace scoof {
    struct DataEngineConfig {
        /// Recent items the cache keeps per (type, key), oldest dropped first; 0 disables the history.
        std::size_t cache_capacity{1024};
        /// Drops data whose ts_event is older than the last one accepted for the same (type, key).
        bool validate_data_sequence{false};
    };
}
