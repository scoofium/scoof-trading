#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace scoof::bybit {
    namespace details {
        // The enumerator named `name` in `names`, in the enum's order.
        template<typename E, std::size_t N>
        constexpr std::optional<E> parse_enum(const std::array<std::string_view, N>& names, const std::string_view name) noexcept {
            for (std::size_t i = 0; i < N; ++i) {
                if (names[i] == name) {
                    return static_cast<E>(i);
                }
            }
            return std::nullopt;
        }
    }

    // Defines `enum class Name` with `to_string(Name)` and `parse<Name>(text)` from the names
    // Bybit writes, listed in the order of the enumerators.
#define SCOOF_BYBIT_ENUM(Name, names, ...)                                                       \
    enum class Name: std::uint8_t { __VA_ARGS__ };                                               \
    namespace details {                                                                          \
        inline constexpr auto Name##_NAMES = std::to_array<std::string_view> names;              \
    }                                                                                            \
    [[nodiscard]]                                                                                \
    constexpr std::string_view to_string(const Name value) noexcept {                            \
        return details::Name##_NAMES[static_cast<std::size_t>(value)];                           \
    }                                                                                            \
    template<>                                                                                   \
    constexpr std::optional<Name> parse<Name>(const std::string_view text) noexcept {            \
        return details::parse_enum<Name>(details::Name##_NAMES, text);                           \
    }

    // The enumerator Bybit writes as `text`, or nothing for a name this library does not know.
    template<typename E>
    constexpr std::optional<E> parse(std::string_view text) noexcept = delete;

    // The product line: which WebSocket endpoint a public topic is on, and what a private
    // update is about.
    SCOOF_BYBIT_ENUM(Category, ({"spot", "linear", "inverse", "option"}),
        Spot, Linear, Inverse, Option)

    SCOOF_BYBIT_ENUM(Side, ({"Buy", "Sell"}),
        Buy, Sell)

    // A snapshot replaces what was known of the topic; a delta changes it.
    SCOOF_BYBIT_ENUM(UpdateType, ({"snapshot", "delta"}),
        Snapshot, Delta)

    // How a trade's price moved against the previous trade's.
    SCOOF_BYBIT_ENUM(TickDirection, ({"PlusTick", "ZeroPlusTick", "MinusTick", "ZeroMinusTick"}),
        PlusTick, ZeroPlusTick, MinusTick, ZeroMinusTick)

    SCOOF_BYBIT_ENUM(KlineInterval, ({"1", "3", "5", "15", "30", "60", "120", "240", "360", "720", "D", "W", "M"}),
        Minute1, Minute3, Minute5, Minute15, Minute30, Hour1, Hour2, Hour4, Hour6, Hour12, Day, Week, Month)

    SCOOF_BYBIT_ENUM(OrderType, ({"Market", "Limit"}),
        Market, Limit)

    SCOOF_BYBIT_ENUM(TimeInForce, ({"GTC", "IOC", "FOK", "PostOnly", "RPI"}),
        GTC, IOC, FOK, PostOnly, RPI)

    SCOOF_BYBIT_ENUM(OrderStatus, ({"New", "PartiallyFilled", "Untriggered", "Rejected", "PartiallyFilledCanceled", "Filled", "Cancelled", "Triggered", "Deactivated"}),
        New, PartiallyFilled, Untriggered, Rejected, PartiallyFilledCanceled, Filled, Cancelled, Triggered, Deactivated)

#undef SCOOF_BYBIT_ENUM
}
