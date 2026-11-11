#pragma once

#include <string>

#include "cli/OptionErrc.h"

namespace scoof::cli {
    // Why a program's command line is refused: the option, and what is wrong with its value.
    struct OptionError final {
        OptionErrc errc = OptionErrc::invalid_value;
        std::string detail; // for people, naming the option
    };
}
