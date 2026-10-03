#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <string_view>
#include <type_traits>

#include "decimal/MathUtils.h"

namespace scoof::fix {
    [[nodiscard]]
    constexpr std::uint32_t count_digits(const std::uint64_t value) noexcept {
        std::uint32_t digits = 1;
        while (digits < std::size(detail::POW10_U64) && value >= detail::POW10_U64[digits]) {
            ++digits;
        }

        return digits;
    }

    // Writes the low `digits` digits of `value`, zero padded on the left, and returns
    // the end of what was written. Digits are produced two at a time from the right.
    constexpr char* write_padded(char* const out, std::uint64_t value, const std::uint32_t digits) noexcept {
        constexpr char pairs[] =
            "00010203040506070809"
            "10111213141516171819"
            "20212223242526272829"
            "30313233343536373839"
            "40414243444546474849"
            "50515253545556575859"
            "60616263646566676869"
            "70717273747576777879"
            "80818283848586878889"
            "90919293949596979899";

        char* const end = out + digits;
        char* cursor = end;
        while (cursor - out >= 2) {
            const std::size_t pair = static_cast<std::size_t>(value % 100) * 2;
            value /= 100;
            *--cursor = pairs[pair + 1];
            *--cursor = pairs[pair];
        }

        if (cursor != out) {
            *--cursor = static_cast<char>('0' + value % 10);
        }

        return end;
    }

    constexpr char* write_uint(char* const out, const std::uint64_t value) noexcept {
        return write_padded(out, value, count_digits(value));
    }

    // Reads exactly `digits` digits, failing on anything else.
    [[nodiscard]]
    constexpr bool read_padded(const char* const text, const std::uint32_t digits, std::uint32_t& out) noexcept {
        std::uint32_t value = 0;
        for (std::uint32_t i = 0; i < digits; ++i) {
            if (!detail::is_digit(text[i])) {
                return false;
            }

            value = value * 10 + static_cast<std::uint32_t>(detail::digit_of(text[i]));
        }

        out = value;
        return true;
    }

    // One or more digits, with a leading '-' for signed T, rejecting values that overflow T.
    template<std::integral T>
    [[nodiscard]]
    constexpr std::optional<T> parse_int(const std::string_view text) noexcept {
        const char* cursor = text.data();
        const char* const end = cursor + text.size();

        bool negative = false;
        if constexpr (std::is_signed_v<T>) {
            if (cursor != end && *cursor == '-') {
                negative = true;
                ++cursor;
            }
        }

        if (cursor == end) {
            return std::nullopt;
        }

        // Short inputs cannot overflow 64 bits, so they skip the per-digit check.
        std::uint64_t magnitude = 0;
        if (static_cast<std::size_t>(end - cursor) <= detail::SAFE_DIGITS) {
            detail::fold_digits<false>(magnitude, cursor, end);
        } else if (!detail::fold_digits<true>(magnitude, cursor, end)) {
            return std::nullopt;
        }

        if (cursor != end) {
            return std::nullopt;
        }

        constexpr std::uint64_t max = std::numeric_limits<T>::max();
        if (negative) {
            if (magnitude > max + 1) {
                return std::nullopt;
            }

            // Negated in the unsigned domain, which also covers the minimum value.
            using U = std::make_unsigned_t<T>;
            return static_cast<T>(static_cast<U>(0u - static_cast<U>(magnitude)));
        }

        if (magnitude > max) {
            return std::nullopt;
        }

        return static_cast<T>(magnitude);
    }
}
