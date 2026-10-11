#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace scoof::details {
    // A string of up to CAPACITY characters, stored inline with its NUL.
    struct SmallString final {
        static constexpr std::size_t CAPACITY = 14;

        constexpr SmallString() noexcept = default;

        constexpr SmallString(const char* data, const std::size_t size) noexcept:
            size(static_cast<std::uint8_t>(size)) {
            std::copy_n(data, size, chars);
            chars[size] = '\0';
        }

        std::uint8_t size{}; // never LargeString::TAG
        char chars[CAPACITY + 1]{};
    };
}
