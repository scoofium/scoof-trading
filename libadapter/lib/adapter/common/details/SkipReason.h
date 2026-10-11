#pragma once

#include <cstdint>

namespace scoof::adapter::details {
    // Why an instrument a venue lists is not converted.
    enum class SkipReason: std::uint8_t {
        unsupported, // what the model has no type for yet, such as options
        closed,      // no longer trading
        invalid,     // limits or currencies the model rejects, e.g. a tick size of zero
    };
}
