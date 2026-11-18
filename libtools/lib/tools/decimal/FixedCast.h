#pragma once

#include <concepts>
#include <optional>
#include <utility>

#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"

// A Fixed<> as another kind of Fixed<>: the same number at the same precision, of another tag
// or raw type, as a parsed decimal becomes a price, or a quantity the decimal of a request.
// What a cast says aloud, which building one value of another's raw() hides, and which a
// static_cast of an unsigned raw to a signed one would wrap past the signed maximum.
namespace scoof {
    // Of the same raw type, where it always holds.
    template<AnyFixed To, FixedRep Raw, typename Tag> requires std::same_as<typename FixedTraits<To>::Rep, Raw>
    [[nodiscard]]
    constexpr To fixed_cast(const Fixed<Raw, Tag> value) noexcept {
        return To(value.raw(), value.precision());
    }

    // Of any raw type: nothing when To's cannot hold the value, below zero for an unsigned one,
    // or past the signed maximum for a signed one.
    template<AnyFixed To, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr std::optional<To> checked_fixed_cast(const Fixed<Raw, Tag> value) noexcept {
        using ToRaw = typename FixedTraits<To>::Rep;
        if (!std::in_range<ToRaw>(value.raw())) {
            return std::nullopt;
        }
        return To(static_cast<ToRaw>(value.raw()), value.precision());
    }
}
