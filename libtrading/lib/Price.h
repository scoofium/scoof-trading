#pragma once

#include <concepts>
#include <iterator>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

namespace scoof {
    static constexpr std::uint8_t DYNAMIC_PRECISION = std::numeric_limits<std::uint8_t>::max();

    namespace detail {
        [[nodiscard]]
        constexpr double pow10(std::uint8_t exp) noexcept {
            double scale = 1.0;
            for (std::uint8_t i = 0; i < exp; ++i) {
                scale *= 10.0;
            }

            return scale;
        }

        // Powers of ten that still fit in the raw value; the largest index is digits10.
        inline constexpr std::uint64_t POW10_U64[] = {
            1ull,
            10ull,
            100ull,
            1000ull,
            10000ull,
            100000ull,
            1000000ull,
            10000000ull,
            100000000ull,
            1000000000ull,
            10000000000ull,
            100000000000ull,
            1000000000000ull,
            10000000000000ull,
            100000000000000ull,
            1000000000000000ull,
            10000000000000000ull,
            100000000000000000ull,
            1000000000000000000ull,
            10000000000000000000ull,
        };

        // A decimal with this many digits always fits, so a parse that stays within the
        // budget needs no overflow check at all.
        inline constexpr std::size_t SAFE_DIGITS = std::numeric_limits<std::uint64_t>::digits10;

        // Shifts `value` one decimal digit left and appends `digit`, reporting overflow
        // instead of wrapping. `value` is left untouched when the operation would overflow.
        [[nodiscard]]
        constexpr bool shift_digit(std::uint64_t& value, std::uint64_t digit) noexcept {
            constexpr std::uint64_t max_raw = std::numeric_limits<std::uint64_t>::max();
            if (value > max_raw / 10) {
                return false;
            }

            const std::uint64_t shifted = value * 10;
            if (shifted > max_raw - digit) {
                return false;
            }

            value = shifted + digit;
            return true;
        }
    }

    template<std::uint8_t P>
    class PriceBase {
    public:
        constexpr explicit PriceBase(std::uint64_t raw, std::uint8_t) noexcept:
            _raw(raw) {}

        [[nodiscard]]
        constexpr std::uint64_t raw() const noexcept {
            return _raw;
        }

    protected:
        std::uint64_t _raw;
        static constexpr std::uint8_t _precision = P;
    };

    template<>
    class PriceBase<DYNAMIC_PRECISION> {
    public:
        constexpr explicit PriceBase(std::uint64_t raw, std::uint8_t precision) noexcept:
            _raw(raw),
            _precision(precision) {}

        [[nodiscard]]
        constexpr std::uint64_t raw() const noexcept {
            return _raw;
        }

    protected:
        std::uint64_t _raw;
        std::uint8_t _precision;
    };

    template<std::uint8_t P = DYNAMIC_PRECISION>
    class Price final: public PriceBase<P> {
    public:
        using PriceBase<P>::PriceBase;

        template<std::floating_point F>
        [[nodiscard]]
        static constexpr std::optional<Price<P>> from(const F price) noexcept requires (P != DYNAMIC_PRECISION) {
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

            return Price<P>(static_cast<std::uint64_t>(ticks), P);
        }

        [[nodiscard]]
        static constexpr std::optional<Price<P>> from(std::string_view price, std::uint8_t precision) noexcept requires (P == DYNAMIC_PRECISION) {
            // The sentinel names "no static scale", so it is not a scale a value can carry.
            if (precision == DYNAMIC_PRECISION) {
                return std::nullopt;
            }

            const char* const begin = price.data();
            const char* const end = begin + price.size();
            const char* cursor = begin;
            std::uint64_t raw = 0;

            // One validating pass that folds as it goes. Digits are accumulated with no
            // overflow check for as long as the digit budget guarantees they fit, which for
            // any price a venue actually quotes is the whole string; the checked form only
            // takes over once the value has grown past what that guarantee covers.
            const char* const unchecked_end = static_cast<std::size_t>(end - cursor) <= detail::SAFE_DIGITS
                ? end
                : cursor + detail::SAFE_DIGITS;

            fold_digits<false>(raw, cursor, unchecked_end);
            if (!fold_digits<true>(raw, cursor, end)) {
                return std::nullopt;
            }

            const std::size_t int_digits = static_cast<std::size_t>(cursor - begin);
            if (int_digits == 0) {
                return std::nullopt;
            }

            // The scaled result holds at most int_digits + precision digits, so the rest of
            // the parse is safe unchecked exactly when that total stays within the budget.
            // Leading zeros are counted too, which only costs a needlessly careful parse.
            const bool fits = int_digits + precision <= detail::SAFE_DIGITS;

            bool round_up = false;
            std::size_t kept = 0;
            if (cursor != end) {
                if (*cursor != '.') {
                    return std::nullopt;
                }

                ++cursor;
                if (cursor == end || !is_digit(*cursor)) {
                    return std::nullopt;
                }

                // Stop at the scale rather than testing a counter on every digit.
                const char* const frac_begin = cursor;
                const char* const frac_limit = static_cast<std::size_t>(end - cursor) < precision
                    ? end
                    : cursor + precision;

                if (fits) {
                    fold_digits<false>(raw, cursor, frac_limit);
                } else if (!fold_digits<true>(raw, cursor, frac_limit)) {
                    return std::nullopt;
                }

                if (cursor != frac_limit) {
                    return std::nullopt;
                }

                kept = static_cast<std::size_t>(cursor - frac_begin);
                if (cursor != end) {
                    // Only the first dropped digit decides the rounding direction; the rest
                    // still have to be digits for the string to be well formed.
                    if (!is_digit(*cursor)) {
                        return std::nullopt;
                    }

                    round_up = digit_of(*cursor) >= 5;
                    for (++cursor; cursor != end && is_digit(*cursor); ++cursor) {
                    }

                    if (cursor != end) {
                        return std::nullopt;
                    }
                }
            }

            const std::size_t padding = precision - kept;
            if (fits) {
                // Branchless on purpose: the padding width varies from quote to quote, so a
                // test here mispredicts more often than the multiply by ten costs.
                scale_by_pow10<false>(raw, padding);

                // Within the budget the half-up carry cannot leave the raw range either.
                return Price<P>(raw + (round_up ? 1 : 0), precision);
            }

            if (!scale_by_pow10<true>(raw, padding)) {
                return std::nullopt;
            }

            if (round_up) {
                if (raw == std::numeric_limits<std::uint64_t>::max()) {
                    return std::nullopt;
                }

                ++raw;
            }

            return Price<P>(raw, precision);
        }

    private:
        // One unsigned compare: anything below '0' wraps past nine.
        [[nodiscard]]
        static constexpr bool is_digit(char c) noexcept {
            return static_cast<unsigned>(static_cast<unsigned char>(c) - '0') < 10u;
        }

        [[nodiscard]]
        static constexpr std::uint64_t digit_of(char c) noexcept {
            return static_cast<std::uint64_t>(static_cast<unsigned char>(c) - '0');
        }

        // Folds digits into `raw` up to `limit`, leaving `cursor` on the first character
        // that is not one. Unchecked the loop is a plain multiply-add the compiler can
        // unroll; checked it reports overflow and leaves `raw` unusable.
        template<bool Checked>
        static constexpr bool fold_digits(std::uint64_t& raw, const char*& cursor, const char* limit) noexcept {
            for (; cursor != limit && is_digit(*cursor); ++cursor) {
                if constexpr (Checked) {
                    if (!detail::shift_digit(raw, digit_of(*cursor))) {
                        return false;
                    }
                } else {
                    raw = raw * 10 + digit_of(*cursor);
                }
            }

            return true;
        }

        // Applies the zero padding as a single multiply instead of one step per digit.
        template<bool Checked>
        static constexpr bool scale_by_pow10(std::uint64_t& raw, std::size_t exp) noexcept {
            if constexpr (Checked) {
                // Zero stays zero at any scale, however absurd the requested precision.
                if (raw == 0) {
                    return true;
                }

                if (exp >= std::size(detail::POW10_U64)) {
                    return false;
                }

                const std::uint64_t factor = detail::POW10_U64[exp];
                if (raw > std::numeric_limits<std::uint64_t>::max() / factor) {
                    return false;
                }

                raw *= factor;
            } else {
                raw *= detail::POW10_U64[exp];
            }

            return true;
        }
    };
}
