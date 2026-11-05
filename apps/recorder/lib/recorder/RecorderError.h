#pragma once

#include <string>

#include "recorder/RecorderErrc.h"

namespace scoof::recorder {
    // Why the recorder cannot be set up as asked: the option, the instrument, the data.
    struct RecorderError final {
        RecorderErrc errc = RecorderErrc::invalid_value;
        std::string detail; // for people
    };
}
