#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace scoof {
    // The enumerator named `name` in `names`, which lists the names in the enum's order, so
    // that an enumerator's value is its name's index; nothing for a name not among them.
    template<typename E, std::size_t N>
    [[nodiscard]]
    constexpr std::optional<E> parse_enum(const std::array<std::string_view, N>& names, const std::string_view name) noexcept {
        for (std::size_t i = 0; i < N; ++i) {
            if (names[i] == name) {
                return static_cast<E>(i);
            }
        }
        return std::nullopt;
    }
}
