#pragma once

#include <cstdint>

namespace scoof::adapter::okx::details {
    // Why an instrument OKX lists is not converted.
    enum class SkipReason: std::uint8_t {
        unsupported, // options, which the model has no type for yet; margin, the spot instrument
                     // again; and OKX's test instruments
        invalid,     // limits or currencies the model rejects, e.g. a tick size of zero
    };
}
