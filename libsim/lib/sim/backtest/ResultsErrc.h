#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::sim {
    // Why a backtest's results could not be written.
    enum class ResultsErrc: std::uint8_t {
        unwritable_directory, // the directory could not be made, or is no directory
        unwritable_file,      // a file in it could not be written through
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const ResultsErrc errc) noexcept {
        switch (errc) {
            case ResultsErrc::unwritable_directory: return "unwritable directory";
            case ResultsErrc::unwritable_file:      return "unwritable file";
        }
        return "?";
    }
}
