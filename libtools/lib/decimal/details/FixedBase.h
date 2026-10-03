#pragma once

#include <cassert>
#include <cstdint>

#include "decimal/DynamicPrecision.h"
#include "decimal/FixedValue.h"

namespace scoof::details {
    // The storage of a Fixed: the raw value, and the precision when it is only known at run time.
    template<std::uint8_t P, FixedRep Raw>
    class FixedBase {
    public:
        constexpr explicit FixedBase(const Raw raw) noexcept:
            _raw(raw) {}

        // The precision is P; passing another is a bug the static type would otherwise hide,
        // e.g. Fixed<4>(123, 2) meaning 0.0123.
        constexpr explicit FixedBase(const Raw raw, [[maybe_unused]] const FixedPrecision precision) noexcept:
            _raw(raw) {
            assert(precision == P && "a static-precision Fixed given another precision");
        }

        [[nodiscard]]
        constexpr Raw raw() const noexcept {
            return _raw;
        }

        [[nodiscard]]
        static constexpr FixedPrecision precision() noexcept {
            return P;
        }

    private:
        Raw _raw;
    };

    template<FixedRep Raw>
    class FixedBase<DYNAMIC_PRECISION, Raw> {
    public:
        constexpr explicit FixedBase(const Raw raw, const FixedPrecision precision) noexcept:
            _raw(raw),
            _precision(precision) {}

        [[nodiscard]]
        constexpr Raw raw() const noexcept {
            return _raw;
        }

        [[nodiscard]]
        constexpr FixedPrecision precision() const noexcept {
            return _precision;
        }

    private:
        Raw _raw;
        FixedPrecision _precision;
    };

    // Static precisions multiply into one that is static too; dynamic ones only with each other.
    template<std::uint8_t A, std::uint8_t B>
    concept FixedMultipliable = (A == DYNAMIC_PRECISION && B == DYNAMIC_PRECISION)
        || (A != DYNAMIC_PRECISION && B != DYNAMIC_PRECISION && A + B < DYNAMIC_PRECISION);

    // The precision of a product of a Fixed<A> and a Fixed<B>.
    template<std::uint8_t A, std::uint8_t B>
    inline constexpr std::uint8_t PRODUCT_PRECISION = A == DYNAMIC_PRECISION ? DYNAMIC_PRECISION : static_cast<std::uint8_t>(A + B);
}