#pragma once

#include <charconv>
#include <concepts>
#include <optional>
#include <string_view>
#include <system_error>

namespace scoof {
    // `text` as a whole number of type N, all of it: nothing if it is empty, has anything but
    // the digits (and, of a signed type, a leading '-'), or is out of N's range. What option
    // parsers, strategies' parameters and file names are read with, so that each refuses the
    // same text.
    template<std::integral N>
    [[nodiscard]]
    constexpr std::optional<N> whole_number(const std::string_view text) noexcept {
        N value{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc{} || end != text.data() + text.size()) {
            return std::nullopt;
        }
        return value;
    }
}
