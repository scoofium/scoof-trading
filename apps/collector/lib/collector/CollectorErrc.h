#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::collector {
    // Why the collector cannot record what it is asked to; its command line is cli::OptionError's.
    enum class CollectorErrc: std::uint8_t {
        invalid_value,      // what cannot be recorded as asked: files of a period they cannot be cut to
        conflict,           // what is asked for twice, or too late: once the recording has started
        unknown_instrument, // an instrument the venue does not list
        not_recordable,     // data the collector does not write, or the feed does not give of an instrument
        write_failed,       // a file beside the recording, as the saved instruments, could not be written
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const CollectorErrc errc) noexcept {
        switch (errc) {
            case CollectorErrc::invalid_value:      return "invalid value";
            case CollectorErrc::conflict:           return "conflict";
            case CollectorErrc::unknown_instrument: return "unknown instrument";
            case CollectorErrc::not_recordable:     return "not recordable";
            case CollectorErrc::write_failed:       return "write failed";
        }
        return "?";
    }
}
