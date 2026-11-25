#pragma once

#include <cstddef>
#include <optional>
#include <string_view>
#include <type_traits>

#include "tools/str/ParseEnum.h"

namespace scoof::protocol {
    // An enum with `enum_names(E)`: the names an exchange writes, listed in the order of the
    // enumerators, and found by argument-dependent lookup.
    template<typename E>
    concept NamedEnum = std::is_enum_v<E> && requires(E e) { enum_names(e); };

    // The enumerator the exchange writes as `text`, or nothing for a name the parsers do not know.
    template<NamedEnum E>
    [[nodiscard]]
    constexpr std::optional<E> parse(const std::string_view text) noexcept {
        return scoof::parse_enum<E>(enum_names(E{}), text);
    }

    // The name the exchange writes for `value`. Each exchange's enum headers bring it into their
    // namespace, so that to_string(value) finds it.
    template<NamedEnum E>
    [[nodiscard]]
    constexpr std::string_view to_string(const E value) noexcept {
        return enum_names(value)[static_cast<std::size_t>(value)];
    }
}
