#pragma once

#include <cstdint>

namespace scoof::robot {
    // Why a command line cannot be taken as it is.
    enum class OptionErrc: std::uint8_t {
        unknown_option,  // an argument that is no option of the program
        missing_value,   // an option without the value it needs
        invalid_value,   // a value that is not what its option takes: no number, no instrument id
        conflict,        // options that cannot be given together, or values that do not go together
        missing_option,  // an option the program cannot do without
        unreadable_file, // a file an option names that cannot be read
        unwritable_file, // a file or directory an option names that cannot be written
        invalid_file,    // a file that is not what its option takes: no JSON, or not a strategy's
    };
}
