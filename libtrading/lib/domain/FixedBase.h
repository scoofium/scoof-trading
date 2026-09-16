#pragma once

#include <cstdint>
#include <limits>

#include "FixedRaw.h"

namespace scoof {
    static constexpr std::uint8_t DYNAMIC_PRECISION = std::numeric_limits<std::uint8_t>::max();

    template<std::uint8_t P>
    class FixedBase {
    public:
        constexpr explicit FixedBase(FixedRaw raw, FixedPrecision) noexcept:
            _raw(raw) {}

        [[nodiscard]]
        constexpr std::uint64_t raw() const noexcept {
            return _raw;
        }

    protected:
        FixedRaw _raw;
        static constexpr FixedPrecision _precision = P;
    };

    template<>
    class FixedBase<DYNAMIC_PRECISION> {
    public:
        constexpr explicit FixedBase(FixedRaw raw, FixedPrecision precision) noexcept:
            _raw(raw),
            _precision(precision) {}

        [[nodiscard]]
        constexpr FixedRaw raw() const noexcept {
            return _raw;
        }

    protected:
        FixedRaw _raw;
        FixedPrecision _precision;
    };
}