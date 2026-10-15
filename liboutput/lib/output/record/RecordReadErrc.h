#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::output {
    enum class RecordReadErrc: std::uint8_t {
        open_failed,         // the file could not be opened
        not_a_record_file,   // it does not start with a record file's header
        unsupported_version, // a version this reader does not know
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const RecordReadErrc errc) noexcept {
        switch (errc) {
            case RecordReadErrc::open_failed:         return "open failed";
            case RecordReadErrc::not_a_record_file:   return "not a record file";
            case RecordReadErrc::unsupported_version: return "unsupported version";
        }
        return "?";
    }
}
