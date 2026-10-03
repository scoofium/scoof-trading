#pragma once

#include <cstdint>
#include <limits>

namespace scoof::detail {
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

    // One unsigned compare: anything below '0' wraps past nine.
    [[nodiscard]]
    static constexpr bool is_digit(char c) noexcept {
        return static_cast<unsigned>(static_cast<unsigned char>(c) - '0') < 10u;
    }

    [[nodiscard]]
    static constexpr std::uint64_t digit_of(char c) noexcept {
        return static_cast<std::uint64_t>(static_cast<unsigned char>(c) - '0');
    }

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
}