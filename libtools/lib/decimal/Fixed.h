#pragma once

#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

#include "details/FixedBase.h"
#include "details/MathUtils.h"
#include "FixedValue.h"
#include "decimal/DynamicPrecision.h"

namespace scoof {
    template<std::uint8_t P = DYNAMIC_PRECISION>
    class Fixed final: public details::FixedBase<P> {
    public:
        using details::FixedBase<P>::FixedBase;
            
        template<std::floating_point F>
        [[nodiscard]]
        static constexpr std::optional<Fixed<P>> from(const F price) noexcept requires (P != DYNAMIC_PRECISION) {
            constexpr double scale = detail::pow10(P);
            constexpr double raw_limit = static_cast<double>(std::numeric_limits<std::uint64_t>::max());

            // Comparisons against NaN are always false, so NaN takes the same branch as a negative price.
            if (!(price >= 0.0)) {
                return std::nullopt;
            }

            const double ticks = price * scale + 0.5;
            if (!(ticks < raw_limit)) {
                return std::nullopt;
            }

            return Fixed<P>(static_cast<std::uint64_t>(ticks), P);
        }

        [[nodiscard]]
        static constexpr std::optional<Fixed<P>> from(std::string_view price, std::uint8_t precision) noexcept requires (P == DYNAMIC_PRECISION) {
            if (precision == DYNAMIC_PRECISION) {
                return std::nullopt;
            }

            const char* const begin = price.data();
            const char* const end = begin + price.size();
            const char* cursor = begin;
            std::uint64_t raw = 0;

            const char* const unchecked_end = static_cast<std::size_t>(end - cursor) <= detail::SAFE_DIGITS
                ? end
                : cursor + detail::SAFE_DIGITS;

            detail::fold_digits<false>(raw, cursor, unchecked_end);
            if (!detail::fold_digits<true>(raw, cursor, end)) {
                return std::nullopt;
            }

            const std::size_t int_digits = static_cast<std::size_t>(cursor - begin);
            if (int_digits == 0) {
                return std::nullopt;
            }

            const bool fits = int_digits + precision <= detail::SAFE_DIGITS;

            bool round_up = false;
            std::size_t kept = 0;
            if (cursor != end) {
                if (*cursor != '.') {
                    return std::nullopt;
                }

                ++cursor;
                if (cursor == end || !detail::is_digit(*cursor)) {
                    return std::nullopt;
                }

                // Stop at the scale rather than testing a counter on every digit.
                const char* const frac_begin = cursor;
                const char* const frac_limit = static_cast<std::size_t>(end - cursor) < precision
                    ? end
                    : cursor + precision;

                if (fits) {
                    detail::fold_digits<false>(raw, cursor, frac_limit);
                } else if (!detail::fold_digits<true>(raw, cursor, frac_limit)) {
                    return std::nullopt;
                }

                if (cursor != frac_limit) {
                    return std::nullopt;
                }

                kept = static_cast<std::size_t>(cursor - frac_begin);
                if (cursor != end) {
                    if (!detail::is_digit(*cursor)) {
                        return std::nullopt;
                    }

                    round_up = detail::digit_of(*cursor) >= 5;
                    for (++cursor; cursor != end && detail::is_digit(*cursor); ++cursor) {
                    }

                    if (cursor != end) {
                        return std::nullopt;
                    }
                }
            }

            const std::size_t padding = precision - kept;
            if (fits) {
                detail::scale_by_pow10<false>(raw, padding);
                return Fixed<P>(raw + (round_up ? 1 : 0), precision);
            }

            if (!detail::scale_by_pow10<true>(raw, padding)) {
                return std::nullopt;
            }

            if (round_up) {
                if (raw == std::numeric_limits<std::uint64_t>::max()) {
                    return std::nullopt;
                }

                ++raw;
            }

            return Fixed<P>(raw, precision);
        }
    };

    template <std::uint8_t P = DYNAMIC_PRECISION>
    Fixed(FixedValue, FixedPrecision) -> Fixed<DYNAMIC_PRECISION>;
}