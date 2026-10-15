#pragma once

#include <cstdint>
#include <string_view>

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

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const OptionErrc errc) noexcept {
        switch (errc) {
            case OptionErrc::unknown_option:  return "unknown option";
            case OptionErrc::missing_value:   return "missing value";
            case OptionErrc::invalid_value:   return "invalid value";
            case OptionErrc::conflict:        return "conflict";
            case OptionErrc::missing_option:  return "missing option";
            case OptionErrc::unreadable_file: return "unreadable file";
            case OptionErrc::unwritable_file: return "unwritable file";
            case OptionErrc::invalid_file:    return "invalid file";
        }
        return "?";
    }
}
