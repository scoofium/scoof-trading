#pragma once

#include <concepts>
#include <cstdint>
#include <optional>
#include <string_view>

#include "decimal/Fixed.h"
#include "Integer.h"
#include "Tags.h"
#include "Timestamp.h"

namespace scoof::fix {
    // One tag=value pair. The value points into the parsed buffer, which must outlive it.
    // Kept to 16 bytes by storing a pointer and a 32-bit size rather than a string_view.
    struct Field final {
        Tag tag;
        std::uint32_t size;
        const char* data;

        [[nodiscard]]
        constexpr std::string_view value() const noexcept {
            return {data, size};
        }

        template<std::integral T = std::int64_t>
        [[nodiscard]]
        constexpr std::optional<T> as_int() const noexcept {
            return parse_int<T>(value());
        }

        [[nodiscard]]
        constexpr std::optional<char> as_char() const noexcept {
            if (size != 1) {
                return std::nullopt;
            }

            return data[0];
        }

        // FIX booleans are 'Y' and 'N'.
        [[nodiscard]]
        constexpr std::optional<bool> as_bool() const noexcept {
            if (size == 1 && (data[0] == 'Y' || data[0] == 'N')) {
                return data[0] == 'Y';
            }

            return std::nullopt;
        }

        // Rounds half up to `precision` digits; negative values are rejected, as in Fixed.
        [[nodiscard]]
        constexpr std::optional<Fixed<>> as_decimal(const FixedPrecision precision) const noexcept {
            return Fixed<>::from(value(), precision);
        }

        [[nodiscard]]
        constexpr std::optional<Timestamp> as_timestamp() const noexcept {
            return parse_timestamp(value());
        }
    };
}
