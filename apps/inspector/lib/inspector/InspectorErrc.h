#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::inspector {
    // Why the inspector cannot run as asked.
    enum class InspectorErrc: std::uint8_t {
        unknown_option, // an argument that is no option of the program
        missing_value,  // no file or directory to inspect
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const InspectorErrc errc) noexcept {
        switch (errc) {
            case InspectorErrc::unknown_option: return "unknown option";
            case InspectorErrc::missing_value:  return "missing value";
        }
        return "?";
    }
}
