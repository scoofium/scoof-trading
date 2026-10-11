#pragma once

#include <cstddef>
#include <string>

#include "adapter/common/instrument/InstrumentLoadErrc.h"

namespace scoof::adapter {
    // Why saved instrument lists could not be read: which of the responses given was not one,
    // and what was wrong with it. Of the codes, a saved response can only be invalid_response,
    // not the venue's instrument list at all, or rejected, an error the venue answered with.
    struct SavedInstrumentsError final {
        InstrumentLoadErrc errc = InstrumentLoadErrc::invalid_response;
        std::size_t response = 0; // its place among those given, from 0
        std::string detail;       // for logging: the parse error, or the venue's message
    };
}
