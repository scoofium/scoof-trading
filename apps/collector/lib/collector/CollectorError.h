#pragma once

#include <string>

#include "collector/CollectorErrc.h"

namespace scoof::collector {
    // Why the collector cannot be set up as asked: the option, the instrument, the data.
    struct CollectorError final {
        CollectorErrc errc = CollectorErrc::invalid_value;
        std::string detail; // for people
    };
}
