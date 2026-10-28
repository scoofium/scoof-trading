#pragma once

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>

namespace scoof {
    template<typename T, typename... Ts>
    inline constexpr bool one_of = (std::same_as<T, Ts> || ...);

    /// Position of T in Ts, or sizeof...(Ts) if T is not one of them.
    template<typename T, typename... Ts>
    consteval std::size_t index_of() noexcept {
        constexpr std::array<bool, sizeof...(Ts)> same{std::same_as<T, Ts>...};
        return static_cast<std::size_t>(std::ranges::find(same, true) - same.begin());
    }

    template<typename... Ts>
    struct sole {
        using type = void;
    };

    template<typename T>
    struct sole<T> {
        using type = T;
    };

    /// The only type in Ts, or void if there are none or several.
    template<typename... Ts>
    using sole_t = sole<Ts...>::type;

    /// True if no type occurs twice in Ts: then each one is first found at its own position.
    template<typename... Ts>
    consteval bool distinct_types() noexcept {
        constexpr std::array<std::size_t, sizeof...(Ts)> first{index_of<Ts, Ts...>()...};
        for (std::size_t i = 0; i < first.size(); ++i) {
            if (first[i] != i) {
                return false;
            }
        }
        return true;
    }

    /// A list of types, kept once and handed whole to the templates made of it, so that it is
    /// written in one place: TypeList<A, B>::apply<T> is T<A, B>, and apply_after<T, X> is
    /// T<X, A, B>, for a template that takes something of its own first.
    template<typename... Ts>
    struct TypeList final {
        template<template<typename...> typename T>
        using apply = T<Ts...>;

        template<template<typename...> typename T, typename... Before>
        using apply_after = T<Before..., Ts...>;
    };
}
