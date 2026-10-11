#pragma once

#include <string>

#include "robot/setup/OptionErrc.h"

namespace scoof::robot {
    // Why a command line cannot be taken as it is.
    struct OptionError final {
        OptionErrc errc = OptionErrc::invalid_value;
        std::string detail; // for the user: the option, and what is wrong with it
    };
}
