#pragma once

#include <array>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string_view>
#include <type_traits>

#include "decimal/Fixed.h"
#include "Decimal.h"
#include "Integer.h"
#include "Tags.h"
#include "Timestamp.h"

// How each value type is written as a FIX field value. Every type has two overloads:
// encoded_size() gives an upper bound on the bytes needed, and encode() writes the
// value and returns its end, or nullptr for a value FIX cannot express.
//
// bool and the integers go through constrained templates on purpose: with a plain
// bool overload a string literal would decay to a pointer and pick bool over
// std::string_view.
namespace scoof::fix {
    [[nodiscard]]
    constexpr std::size_t encoded_size(const std::string_view value) noexcept {
        return value.size();
    }

    inline char* encode(char* const out, const std::string_view value) noexcept {
        std::memcpy(out, value.data(), value.size());
        return out + value.size();
    }

    [[nodiscard]]
    constexpr std::size_t encoded_size(char) noexcept {
        return 1;
    }

    constexpr char* encode(char* const out, const char value) noexcept {
        *out = value;
        return out + 1;
    }

    template<std::same_as<bool> B>
    [[nodiscard]]
    constexpr std::size_t encoded_size(B) noexcept {
        return 1;
    }

    template<std::same_as<bool> B>
    constexpr char* encode(char* const out, const B value) noexcept {
        *out = value ? 'Y' : 'N';
        return out + 1;
    }

    template<typename T>
    concept Integer = std::integral<T> && !std::same_as<T, bool> && !std::same_as<T, char>;

    template<Integer T>
    [[nodiscard]]
    constexpr std::size_t encoded_size(T) noexcept {
        // A sign and the twenty digits of the largest 64-bit value.
        return 21;
    }

    template<Integer T>
    constexpr char* encode(char* out, const T value) noexcept {
        if constexpr (std::is_signed_v<T>) {
            if (value < 0) {
                *out++ = '-';
                // Negated in the unsigned domain so the minimum value does not overflow.
                return write_uint(out, 0ull - static_cast<std::uint64_t>(value));
            }
        }

        return write_uint(out, static_cast<std::uint64_t>(value));
    }

    [[nodiscard]]
    constexpr std::size_t encoded_size(const Decimal value) noexcept {
        // A sign, twenty digits, the point and the fraction.
        return 22 + value.precision;
    }

    constexpr char* encode(char* out, const Decimal value) noexcept {
        if (value.precision >= std::size(detail::POW10_U64)) {
            return nullptr;
        }

        if (value.negative && value.magnitude != 0) {
            *out++ = '-';
        }

        const std::uint64_t scale = detail::POW10_U64[value.precision];
        out = write_uint(out, value.magnitude / scale);
        if (value.precision == 0) {
            return out;
        }

        *out++ = '.';
        return write_padded(out, value.magnitude % scale, value.precision);
    }

    template<FixedPrecision P> requires (P != DYNAMIC_PRECISION)
    [[nodiscard]]
    constexpr std::size_t encoded_size(const Fixed<P>& value) noexcept {
        return encoded_size(Decimal{value.raw(), P});
    }

    template<FixedPrecision P> requires (P != DYNAMIC_PRECISION)
    constexpr char* encode(char* const out, const Fixed<P>& value) noexcept {
        return encode(out, Decimal{value.raw(), P});
    }

    template<typename D>
    [[nodiscard]]
    constexpr std::size_t encoded_size(std::chrono::sys_time<D>) noexcept {
        return TIMESTAMP_SIZE<D>;
    }

    template<typename D>
    constexpr char* encode(char* const out, const std::chrono::sys_time<D> value) noexcept {
        return write_timestamp(out, value);
    }

    template<typename T>
    concept Encodable = requires(char* out, const T& value) {
        { encoded_size(value) } -> std::same_as<std::size_t>;
        { encode(out, value) } -> std::same_as<char*>;
    };

    // "TAG=" spelled out at compile time, so writing a known tag is one small copy.
    template<Tag TAG>
    inline constexpr auto TAG_PREFIX = [] {
        constexpr std::uint32_t digits = count_digits(TAG);
        std::array<char, digits + 1> prefix{};
        write_padded(prefix.data(), TAG, digits);
        prefix[digits] = '=';
        return prefix;
    }();
}
