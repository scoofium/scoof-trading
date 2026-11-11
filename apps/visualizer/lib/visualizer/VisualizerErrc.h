#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::visualizer {
    // Why the viewer cannot show what it was asked to; its command line is cli::OptionError's.
    enum class VisualizerErrc: std::uint8_t {
        no_data,     // no file of the bars asked for, or no directory to look in
        read_failed, // a file of them could not be read through
        cancelled,   // the load was stopped before it was through
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const VisualizerErrc errc) noexcept {
        switch (errc) {
            case VisualizerErrc::no_data:     return "no data";
            case VisualizerErrc::read_failed: return "read failed";
            case VisualizerErrc::cancelled:   return "cancelled";
        }
        return "?";
    }
}
