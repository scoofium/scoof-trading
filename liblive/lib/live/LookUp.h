#pragma once

#include <cstdint>

namespace scoof::live {
    // What asking the venue about an order came to.
    enum class LookUp: std::uint8_t {
        found,  // the venue has it; what it says of it is applied
        absent, // the venue has no such order
        failed, // no answer, or none to go by
    };
}
