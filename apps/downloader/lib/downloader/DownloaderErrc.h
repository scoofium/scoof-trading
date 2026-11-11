#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::downloader {
    // Why the downloader cannot keep what it fetched; its command line is cli::OptionError's.
    enum class DownloaderErrc: std::uint8_t {
        invalid_value, // bars that are not of the day's file: of another type, or instrument
        write_failed,  // a day's file could not be written
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const DownloaderErrc errc) noexcept {
        switch (errc) {
            case DownloaderErrc::invalid_value: return "invalid value";
            case DownloaderErrc::write_failed:  return "write failed";
        }
        return "?";
    }
}
