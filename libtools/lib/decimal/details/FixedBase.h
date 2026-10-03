#pragma once

#include <cstdint>

#include "decimal/FixedValue.h"
#include "decimal/DynamicPrecision.h"

namespace scoof::details {

    template<std::uint8_t P, typename Raw>
    class FixedBase {
    public:
        constexpr explicit FixedBase(Raw raw, FixedPrecision) noexcept:
            _raw(raw) {}

        [[nodiscard]]
        constexpr Raw raw() const noexcept {
            return _raw;
        }

        [[nodiscard]]
        static constexpr FixedPrecision precision() noexcept {
            return _precision;
        }

    protected:
        Raw _raw;
        static constexpr FixedPrecision _precision = P;
    };

    template<typename Raw>
    class FixedBase<DYNAMIC_PRECISION, Raw> {
    public:
        constexpr explicit FixedBase(Raw raw, FixedPrecision precision) noexcept:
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

    protected:
        Raw _raw;
        FixedPrecision _precision;
    };
}