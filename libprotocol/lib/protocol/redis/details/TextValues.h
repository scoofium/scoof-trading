#pragma once

#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

#include "model/domain/InstrumentId.h"
#include "protocol/common/DecimalText.h"
#include "tools/decimal/DynamicFixed.h"

// The values of the schemas' fields as Redis holds them, text: what a field of each type is
// written as, and read back from. Enums are their fields', as EnumField lists the values.
namespace scoof::redis::details {
    template<typename V>
    inline constexpr bool is_text = std::is_same_v<V, std::string_view>;

    template<typename V>
    [[nodiscard]]
    std::optional<V> integer_of(const std::string_view text) noexcept {
        V value{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc{} || end != text.data() + text.size()) {
            return std::nullopt;
        }
        return value;
    }

    // Decimals are written at their precision, trailing zeros and all, so that the precision is
    // read back from the text; times as milliseconds since the Unix epoch.
    template<typename V>
    [[nodiscard]]
    std::string text_of(const V& value) {
        if constexpr (std::is_same_v<V, InstrumentId>) {
            return std::string(value.value());
        } else if constexpr (std::is_same_v<V, std::chrono::milliseconds>) {
            return std::to_string(value.count());
        } else if constexpr (is_text<V>) {
            return std::string(value);
        } else if constexpr (std::is_enum_v<V>) {
            return std::string(to_string(value));
        } else {
            static_assert(DynamicFixed<V>, "a value of a type the Redis format does not know");
            return std::format("{}", value);
        }
    }

    // The value `text` holds, at the precision it was written with for a decimal; nothing for
    // text that is not one, or a decimal below zero of a type that cannot be. Text is taken as
    // it is: it views `text`.
    template<typename V>
    [[nodiscard]]
    std::optional<V> value_of(const std::string_view text) noexcept {
        if constexpr (std::is_same_v<V, InstrumentId>) {
            return InstrumentId::from(text);
        } else if constexpr (std::is_same_v<V, std::chrono::milliseconds>) {
            const auto ms = integer_of<std::int64_t>(text);
            return ms ? std::optional(std::chrono::milliseconds(*ms)) : std::nullopt;
        } else if constexpr (is_text<V>) {
            return text;
        } else {
            static_assert(DynamicFixed<V>, "a value of a type the Redis format does not know");
            using Rep = typename DynamicFixedTraits<V>::Rep;
            const auto value = protocol::parse_decimal(text);
            if (!value || (std::is_unsigned_v<Rep> && value->raw() < 0)) {
                return std::nullopt;
            }
            return V(static_cast<Rep>(value->raw()), value->precision());
        }
    }

    // The enumerator of `values` whose name is `text`.
    template<typename E, std::size_t N>
    [[nodiscard]]
    std::optional<E> enum_of(const std::string_view text, const std::array<E, N>& values) noexcept {
        for (const E value: values) {
            if (to_string(value) == text) {
                return value;
            }
        }
        return std::nullopt;
    }
}
