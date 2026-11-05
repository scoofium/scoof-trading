#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <variant>
#include <vector>

#include "model/bar/BarType.h"
#include "model/book/OrderBookDelta.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Timestamp.h"
#include "model/position/Commission.h"
#include "protocol/common/DecimalText.h"
#include "tools/decimal/DynamicFixed.h"

// The values of the schemas' fields as Redis holds them, text: what a value of each kind is
// written as, and read back from. Enums are their fields', as EnumField lists the values.
//
// - text as it is; instrument ids and bar types as they are written;
// - decimals at their precision, trailing zeros and all, so that the precision is read back;
// - times as milliseconds since the Unix epoch; whole numbers in decimal; flags as "1" or "0";
//   other numbers (doubles) in the shortest form that reads back the same;
// - a variant as the value it holds;
// - lists as their items' text joined by ';', "" for none: book deltas each as
//   "add,<side>,<price>,<size>", "update,<side>,<price>,<size>", "delete,<side>,<price>" or
//   "clear", with sides "bid" and "ask"; commissions each as "<currency>=<amount>".
namespace scoof::redis::details {
    inline constexpr char LIST_SEPARATOR = ';';

    // A number, all of `text`: a whole one, or of a floating type.
    template<typename V>
    [[nodiscard]]
    std::optional<V> number_of(const std::string_view text) noexcept {
        V value{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc{} || end != text.data() + text.size()) {
            return std::nullopt;
        }
        return value;
    }

    // A decimal at the precision it was written with; nothing for one below zero of a type
    // that cannot be.
    template<DynamicFixed V>
    [[nodiscard]]
    std::optional<V> decimal_of(const std::string_view text) noexcept {
        using Rep = typename DynamicFixedTraits<V>::Rep;
        const auto value = protocol::parse_decimal(text);
        if (!value || (std::is_unsigned_v<Rep> && value->raw() < 0)) {
            return std::nullopt;
        }
        return V(static_cast<Rep>(value->raw()), value->precision());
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

    // The items of lists, as they are written and read back.
    [[nodiscard]]
    std::string item_text(const OrderBookDelta& delta);
    [[nodiscard]]
    std::string item_text(const Commission& commission);
    [[nodiscard]]
    std::optional<OrderBookDelta> delta_of(std::string_view text) noexcept;

    template<typename V>
    struct VariantOf: std::false_type {};

    template<typename... Vs>
    struct VariantOf<std::variant<Vs...>>: std::true_type {};

    template<typename V>
    struct ListOf: std::false_type {};

    template<typename E>
    struct ListOf<std::span<const E>>: std::true_type {};

    template<typename V>
    [[nodiscard]]
    std::string text_of(const V& value) {
        if constexpr (std::is_same_v<V, std::string_view>) {
            return std::string(value);
        } else if constexpr (std::is_same_v<V, InstrumentId>) {
            return std::string(value.value());
        } else if constexpr (std::is_same_v<V, BarType>) {
            return value.to_string();
        } else if constexpr (std::is_same_v<V, std::chrono::milliseconds>) {
            return std::to_string(value.count());
        } else if constexpr (AnyTimestamp<V>) {
            return std::to_string(value.since_epoch().count());
        } else if constexpr (std::is_same_v<V, bool>) {
            return value ? "1" : "0";
        } else if constexpr (std::is_enum_v<V>) {
            return std::string(to_string(value));
        } else if constexpr (std::is_integral_v<V>) {
            // Promoted first, so that a FixedPrecision, an unsigned char, is a number.
            return std::to_string(+value);
        } else if constexpr (std::is_floating_point_v<V>) {
            return std::format("{}", value);
        } else if constexpr (DynamicFixed<V>) {
            return std::format("{}", value);
        } else if constexpr (VariantOf<V>::value) {
            return std::visit([](const auto& held) { return text_of(held); }, value);
        } else {
            static_assert(ListOf<V>::value, "a value of a kind the Redis format does not know");
            std::string text;
            for (const auto& item: value) {
                if (!text.empty()) {
                    text.push_back(LIST_SEPARATOR);
                }
                text += item_text(item);
            }
            return text;
        }
    }

    // The value `text` holds; nothing for text that is not one. Text is taken as it is: it views
    // `text`. Of lists, only book deltas are read back.
    template<typename V>
    [[nodiscard]]
    std::optional<V> value_of(const std::string_view text) {
        if constexpr (std::is_same_v<V, std::string_view>) {
            return text;
        } else if constexpr (std::is_same_v<V, InstrumentId>) {
            return InstrumentId::from(text);
        } else if constexpr (std::is_same_v<V, BarType>) {
            return BarType::from(text);
        } else if constexpr (std::is_same_v<V, std::chrono::milliseconds> || AnyTimestamp<V>) {
            const auto ms = number_of<std::int64_t>(text);
            return ms ? std::optional(V(std::chrono::milliseconds(*ms))) : std::nullopt;
        } else if constexpr (std::is_same_v<V, bool>) {
            return text == "1" ? std::optional(true) : text == "0" ? std::optional(false) : std::nullopt;
        } else if constexpr (std::is_integral_v<V>) {
            return number_of<V>(text);
        } else if constexpr (std::is_floating_point_v<V>) {
            return number_of<V>(text);
        } else if constexpr (DynamicFixed<V>) {
            return decimal_of<V>(text);
        } else {
            static_assert(std::is_same_v<V, std::vector<OrderBookDelta>>, "a value of a kind the Redis format does not read");
            V items;
            if (text.empty()) {
                return items;
            }
            items.reserve(static_cast<std::size_t>(std::count(text.begin(), text.end(), LIST_SEPARATOR)) + 1);
            std::string_view rest = text;
            while (true) {
                const auto end = rest.find(LIST_SEPARATOR);
                const auto item = delta_of(rest.substr(0, end));
                if (!item) {
                    return std::nullopt;
                }
                items.push_back(*item);
                if (end == std::string_view::npos) {
                    return items;
                }
                rest.remove_prefix(end + 1);
            }
        }
    }
}
