#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace scoof::details {
    // The enumerator named `name` in `names`, in the enum's order.
    template<typename E, std::size_t N>
    constexpr std::optional<E> parse_enum(const std::array<std::string_view, N>& names, const std::string_view name) noexcept {
        for (std::size_t i = 0; i < N; ++i) {
            if (names[i] == name) {
                return static_cast<E>(i);
            }
        }
        return std::nullopt;
    }
}
