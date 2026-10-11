#pragma once

#include <charconv>
#include <optional>
#include <string_view>
#include <system_error>

namespace scoof::robot {
    // `text` as a whole number, all of it: what the option parsers and the strategies read
    // numbers with.
    template<typename N>
    [[nodiscard]]
    std::optional<N> whole_number(const std::string_view text) {
        N value{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc{} || end != text.data() + text.size()) {
            return std::nullopt;
        }
        return value;
    }
}
