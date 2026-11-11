#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::cli {
    // Why a program's command line is refused, whatever the program: what each program's
    // parser of its options fails with, so that every program says it alike.
    enum class OptionErrc: std::uint8_t {
        unknown_option, // an argument that is no option of the program
        missing_value,  // an option without the value it needs, or what must be given and is not
        invalid_value,  // a value that is not what its option takes
        conflict,       // what is given twice, or options that do not go together
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const OptionErrc errc) noexcept {
        switch (errc) {
            case OptionErrc::unknown_option: return "unknown option";
            case OptionErrc::missing_value:  return "missing value";
            case OptionErrc::invalid_value:  return "invalid value";
            case OptionErrc::conflict:       return "conflict";
        }
        return "?";
    }
}
