#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::downloader {
    // Why the downloader cannot be set up as asked, or cannot keep what it fetched.
    enum class DownloaderErrc: std::uint8_t {
        unknown_option, // an argument that is no option of the program
        missing_value,  // an option without the value it needs, or one that must be given and is not
        invalid_value,  // a value that is not what its option takes: no day, no bars a venue has
        conflict,       // what is asked for twice
        write_failed,   // a day's file could not be written
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const DownloaderErrc errc) noexcept {
        switch (errc) {
            case DownloaderErrc::unknown_option: return "unknown option";
            case DownloaderErrc::missing_value:  return "missing value";
            case DownloaderErrc::invalid_value:  return "invalid value";
            case DownloaderErrc::conflict:       return "conflict";
            case DownloaderErrc::write_failed:   return "write failed";
        }
        return "?";
    }
}
