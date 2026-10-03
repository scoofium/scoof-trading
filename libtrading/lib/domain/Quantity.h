#pragma once

#include <concepts>
#include <cstdint>
#include <optional>
#include <string_view>

#include "decimal/DynamicPrecision.h"
#include "decimal/Fixed.h"

namespace scoof {
    template<std::uint8_t P>
    class Quantity;

    namespace details {
        // Wraps the result of a Fixed operation that may have failed.
        template<std::uint8_t P>
        constexpr std::optional<Quantity<P>> to_quantity(const std::optional<Fixed<P>> value) noexcept {
            if (!value) {
                return std::nullopt;
            }
            return Quantity<P>(*value);
        }
    }

    // An amount of an instrument: never negative, so a Fixed, kept apart from other Fixed
    // values. Quantities add, subtract, compare, and scale and divide by counts (a lot size
    // times a number of lots); times a Price they make Money. The rules are Fixed's.
    template<std::uint8_t P = DYNAMIC_PRECISION>
    class Quantity final {
    public:
        constexpr explicit Quantity(const FixedValue raw, const FixedPrecision precision) noexcept:
            _value(raw, precision) {}

        constexpr explicit Quantity(const Fixed<P> value) noexcept:
            _value(value) {}

        [[nodiscard]]
        constexpr FixedValue raw() const noexcept {
            return _value.raw();
        }

        [[nodiscard]]
        constexpr FixedPrecision precision() const noexcept {
            return _value.precision();
        }

        [[nodiscard]]
        constexpr Fixed<P> value() const noexcept {
            return _value;
        }

        template<std::floating_point F>
        [[nodiscard]]
        static constexpr std::optional<Quantity> from(const F value) noexcept requires (P != DYNAMIC_PRECISION) {
            return details::to_quantity(Fixed<P>::from(value));
        }

        [[nodiscard]]
        static constexpr std::optional<Quantity> from(const std::string_view text, const FixedPrecision precision) noexcept requires (P == DYNAMIC_PRECISION) {
            return details::to_quantity(Fixed<P>::from(text, precision));
        }

    private:
        Fixed<P> _value;
    };

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr bool operator==(const Quantity<P> a, const Quantity<P> b) noexcept {
        return a.value() == b.value();
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr std::strong_ordering operator<=>(const Quantity<P> a, const Quantity<P> b) noexcept {
        return a.value() <=> b.value();
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr Quantity<P> operator+(const Quantity<P> a, const Quantity<P> b) noexcept {
        return Quantity<P>(a.value() + b.value());
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr Quantity<P> operator-(const Quantity<P> a, const Quantity<P> b) noexcept {
        return Quantity<P>(a.value() - b.value());
    }

    template<std::uint8_t P>
    constexpr Quantity<P>& operator+=(Quantity<P>& a, const Quantity<P> b) noexcept {
        return a = a + b;
    }

    template<std::uint8_t P>
    constexpr Quantity<P>& operator-=(Quantity<P>& a, const Quantity<P> b) noexcept {
        return a = a - b;
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr Quantity<P> operator*(const Quantity<P> a, const std::uint64_t count) noexcept {
        return Quantity<P>(a.value() * count);
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr Quantity<P> operator*(const std::uint64_t count, const Quantity<P> a) noexcept {
        return a * count;
    }

    // Rounds half up, as Fixed does.
    template<std::uint8_t P>
    [[nodiscard]]
    constexpr Quantity<P> operator/(const Quantity<P> a, const std::uint64_t divisor) noexcept {
        return Quantity<P>(a.value() / divisor);
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr std::optional<Quantity<P>> checked_add(const Quantity<P> a, const Quantity<P> b) noexcept {
        return details::to_quantity(checked_add(a.value(), b.value()));
    }

    // Nothing when `b` is greater than `a`, as there are no negative quantities.
    template<std::uint8_t P>
    [[nodiscard]]
    constexpr std::optional<Quantity<P>> checked_sub(const Quantity<P> a, const Quantity<P> b) noexcept {
        return details::to_quantity(checked_sub(a.value(), b.value()));
    }

    template<std::uint8_t P>
    [[nodiscard]]
    constexpr std::optional<Quantity<P>> checked_mul(const Quantity<P> a, const std::uint64_t count) noexcept {
        return details::to_quantity(checked_mul(a.value(), count));
    }

    template<std::uint8_t R, std::uint8_t P> requires (P != DYNAMIC_PRECISION && R != DYNAMIC_PRECISION)
    [[nodiscard]]
    constexpr std::optional<Quantity<R>> rescale(const Quantity<P> value) noexcept {
        return details::to_quantity(rescale<R>(value.value()));
    }

    [[nodiscard]]
    constexpr std::optional<Quantity<>> rescale(const Quantity<> value, const FixedPrecision precision) noexcept {
        return details::to_quantity(rescale(value.value(), precision));
    }
}
