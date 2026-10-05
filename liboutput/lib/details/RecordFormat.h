#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string_view>

// The format of record files, which RecordWriter writes and RecordReader reads:
//
//     header:  "SCOOFREC" (8 bytes), version (4), flags (4), the numbers little-endian
//     records: payload length (4, little-endian), then the payload, back to back to the end
//
// What a payload holds is up to whoever writes it, such as a strategy dumping what it saw
// and did, for replay.
namespace scoof::output::details::record_format {
    inline constexpr std::string_view MAGIC = "SCOOFREC";
    inline constexpr std::uint32_t VERSION = 1;
    inline constexpr std::size_t HEADER_SIZE = 16;
    inline constexpr std::size_t LENGTH_SIZE = 4;

    // `value` as 4 little-endian bytes.
    [[nodiscard]]
    constexpr std::array<char, 4> little_endian(const std::uint32_t value) noexcept {
        return {static_cast<char>(value & 0xff), static_cast<char>(value >> 8 & 0xff), static_cast<char>(value >> 16 & 0xff),
                static_cast<char>(value >> 24 & 0xff)};
    }

    [[nodiscard]]
    constexpr std::uint32_t from_little_endian(const unsigned char* bytes) noexcept {
        return static_cast<std::uint32_t>(bytes[0]) | static_cast<std::uint32_t>(bytes[1]) << 8 | static_cast<std::uint32_t>(bytes[2]) << 16
            | static_cast<std::uint32_t>(bytes[3]) << 24;
    }

    // The header of a file of this version.
    [[nodiscard]]
    constexpr std::array<char, HEADER_SIZE> header() noexcept {
        std::array<char, HEADER_SIZE> out{};
        for (std::size_t i = 0; i < MAGIC.size(); ++i) {
            out[i] = MAGIC[i];
        }
        const auto version = little_endian(VERSION);
        for (std::size_t i = 0; i < 4; ++i) {
            out[8 + i] = version[i];
        }
        return out; // flags: none yet
    }
}
