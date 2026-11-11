#pragma once

#include <string>

#include "inspector/InspectorErrc.h"

namespace scoof::inspector {
    // Why the inspector cannot run as asked: the argument, and what is wrong with it.
    struct InspectorError final {
        InspectorErrc errc = InspectorErrc::unknown_option;
        std::string detail; // for people
    };
}
