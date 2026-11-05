#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::recorder {
    // Why the recorder cannot be set up, or cannot record what it is asked to.
    enum class RecorderErrc: std::uint8_t {
        unknown_option,     // an argument that is no option of the program
        missing_value,      // an option without the value it needs
        invalid_value,      // a value that is not what its option takes: no number, no data recorded
        conflict,           // what is asked for twice, or too late: once the recording has started
        unknown_instrument, // an instrument the venue does not list
        not_recordable,     // data the recorder does not write, or the feed does not give of an instrument
        write_failed,       // a file beside the recording, as the saved instruments, could not be written
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const RecorderErrc errc) noexcept {
        switch (errc) {
            case RecorderErrc::unknown_option:     return "unknown option";
            case RecorderErrc::missing_value:      return "missing value";
            case RecorderErrc::invalid_value:      return "invalid value";
            case RecorderErrc::conflict:           return "conflict";
            case RecorderErrc::unknown_instrument: return "unknown instrument";
            case RecorderErrc::not_recordable:     return "not recordable";
            case RecorderErrc::write_failed:       return "write failed";
        }
        return "?";
    }
}
