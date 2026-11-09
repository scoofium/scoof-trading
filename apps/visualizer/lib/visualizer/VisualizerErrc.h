#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::visualizer {
    // Why the viewer cannot be set up as asked, or cannot show what it was asked to.
    enum class VisualizerErrc: std::uint8_t {
        unknown_option, // an argument that is no option of the program
        missing_value,  // an option without the value it needs, or one that must be given and is not
        invalid_value,  // a value that is not what its option takes: no day, no instrument id, no bars of time
        conflict,       // options that do not go together, as --bars without the --instrument it is of
        no_data,        // no file of the bars asked for, or no directory to look in
        read_failed,    // a file of them could not be read through
        cancelled,      // the load was stopped before it was through
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const VisualizerErrc errc) noexcept {
        switch (errc) {
            case VisualizerErrc::unknown_option: return "unknown option";
            case VisualizerErrc::missing_value:  return "missing value";
            case VisualizerErrc::invalid_value:  return "invalid value";
            case VisualizerErrc::conflict:       return "conflict";
            case VisualizerErrc::no_data:        return "no data";
            case VisualizerErrc::read_failed:    return "read failed";
            case VisualizerErrc::cancelled:      return "cancelled";
        }
        return "?";
    }
}
