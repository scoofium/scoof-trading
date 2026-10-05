#pragma once

#include <cstdint>

namespace scoof::adapter::bybit::details {
    // Why an instrument Bybit lists is not converted.
    enum class SkipReason: std::uint8_t {
        unsupported, // options, which the model has no type for yet
        closed,      // no longer trading
        invalid,     // limits or currencies the model rejects, e.g. a tick size of zero
    };
}
