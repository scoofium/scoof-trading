#pragma once

#include <concepts>
#include <type_traits>

namespace scoof {
    // That `T` is one of `Ts`, whatever its const and reference: for one lambda of an
    // Overloaded visitor to take several alternatives alike, as the messages of another stream
    // that a feed passes over,
    //
    //   [](const OneOf<OrderUpdate, AccountUpdate> auto&) {}, // the private stream's
    //
    // and still name them, so that an alternative a variant gains is in no list, and fails to
    // compile until it is placed, where an `auto` alone would take it unseen.
    template<typename T, typename... Ts>
    concept OneOf = (std::same_as<std::remove_cvref_t<T>, Ts> || ...);
}
