#pragma once

#include <concepts>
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

        // Parses `digits[.digits]` exactly, without going through a binary float. `precision`
        // is the scale the result is stored at: digits past it are dropped, rounding half up,
        // and shorter fractions are zero padded. Anything else - an empty or malformed string,
        // a sign, whitespace, or a value that overflows the raw range - yields nullopt.
        [[nodiscard]]
        static constexpr std::optional<Price<P>> from(std::string_view price, std::uint8_t precision) noexcept requires (P == DYNAMIC_PRECISION) {
            // The sentinel names "no static scale", so it is not a scale a value can carry.
            if (precision == DYNAMIC_PRECISION) {
                return std::nullopt;
            }

            std::uint64_t raw = 0;
            std::size_t pos = 0;
            for (; pos < price.size() && is_digit(price[pos]); ++pos) {
                if (!detail::shift_digit(raw, digit_of(price[pos]))) {
                    return std::nullopt;
                }
            }

            if (pos == 0) {
                return std::nullopt;
            }

            std::uint8_t taken = 0;
            bool round_up = false;
            if (pos != price.size()) {
                if (price[pos] != '.') {
                    return std::nullopt;
                }

                ++pos;
                if (pos == price.size()) {
                    return std::nullopt;
                }

                bool dropped = false;
                for (; pos < price.size(); ++pos) {
                    if (!is_digit(price[pos])) {
                        return std::nullopt;
                    }

                    const std::uint64_t digit = digit_of(price[pos]);
                    if (taken < precision) {
                        if (!detail::shift_digit(raw, digit)) {
                            return std::nullopt;
                        }

                        ++taken;
                    } else if (!dropped) {
                        // Only the first dropped digit decides the rounding direction.
                        round_up = digit >= 5;
                        dropped = true;
                    }
                }
            }

            for (; taken < precision; ++taken) {
                if (!detail::shift_digit(raw, 0)) {
                    return std::nullopt;
                }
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
        [[nodiscard]]
        static constexpr bool is_digit(char c) noexcept {
            return c >= '0' && c <= '9';
        }

        [[nodiscard]]
        static constexpr std::uint64_t digit_of(char c) noexcept {
            return static_cast<std::uint64_t>(c - '0');
        }
    };
}
