#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::csv {
    // Why scoof_csv cannot run as asked.
    enum class CsvErrc: std::uint8_t {
        unknown_option, // an argument that is no option of the program
        missing_value,  // an option without the value it needs, or no file to write
        invalid_value,  // a value that is not what its option takes
        conflict,       // what is asked for twice
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const CsvErrc errc) noexcept {
        switch (errc) {
            case CsvErrc::unknown_option: return "unknown option";
            case CsvErrc::missing_value:  return "missing value";
            case CsvErrc::invalid_value:  return "invalid value";
            case CsvErrc::conflict:       return "conflict";
        }
        return "?";
    }
}
