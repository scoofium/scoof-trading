#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>
#include <type_traits>

namespace scoof::bybit::details {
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

    // An enum with `enum_names(E)`: the names Bybit writes, listed in the order of the enumerators.
    template<typename E>
    concept BybitEnum = std::is_enum_v<E> && requires(E e) { enum_names(e); };

    // The enumerator Bybit writes as `text`, or nothing for a name this library does not know.
    template<BybitEnum E>
    constexpr std::optional<E> parse(const std::string_view text) noexcept {
        return details::parse_enum<E>(enum_names(E{}), text);
    }
}
