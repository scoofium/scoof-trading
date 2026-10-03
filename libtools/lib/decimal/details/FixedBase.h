#pragma once

#include <cstdint>

#include "decimal/FixedValue.h"
#include "decimal/DynamicPrecision.h"

namespace scoof::details {

    template<std::uint8_t P>
    class FixedBase {
    public:
        constexpr explicit FixedBase(FixedValue raw, FixedPrecision) noexcept:
            _raw(raw) {}

        [[nodiscard]]
        constexpr std::uint64_t raw() const noexcept {
            return _raw;
        }

        [[nodiscard]]
        static constexpr FixedPrecision precision() noexcept {
            return _precision;
        }

    protected:
        FixedValue _raw;
        static constexpr FixedPrecision _precision = P;
    };

    template<>
    class FixedBase<DYNAMIC_PRECISION> {
    public:
        constexpr explicit FixedBase(FixedValue raw, FixedPrecision precision) noexcept:
            _raw(raw),
            _precision(precision) {}

        [[nodiscard]]
        constexpr FixedValue raw() const noexcept {
            return _raw;
        }

        [[nodiscard]]
        constexpr FixedPrecision precision() const noexcept {
            return _precision;
        }

    protected:
        FixedValue _raw;
        FixedPrecision _precision;
    };
}