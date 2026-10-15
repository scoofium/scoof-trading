#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof::sim {
    // When a resting limit order fills on a trade at its own price, which the data does not
    // say outright: the trade took some of what rested there, not necessarily the order.
    enum class TouchFill: std::uint8_t {
        // Never: only once a trade goes through its price, or the book crosses it. The surest,
        // and the least an order would have got.
        Never,
        // Once what stood ahead of it in the queue has traded: an order joins the back of what
        // its price showed when it came to rest, and each trade there since moves it up; what
        // a trade has left after the queue fills it, in part if need be. See OrderMatcher.
        Queue,
        // On every trade at its price by an aggressor of the other side, up to the trade's
        // size, as if it stood first: the most an order could have got. Orders of one price
        // share a trade, in the order they came.
        Always,
    };

    // Its name, as a backtest's command line takes it and its report says it.
    [[nodiscard]]
    constexpr std::string_view to_string(const TouchFill touch) noexcept {
        switch (touch) {
            case TouchFill::Never:  return "never";
            case TouchFill::Queue:  return "queue";
            case TouchFill::Always: return "always";
        }
        return "?";
    }

    // The way of filling named `name`, as to_string() writes it.
    [[nodiscard]]
    constexpr std::optional<TouchFill> parse_touch_fill(const std::string_view name) noexcept {
        for (const TouchFill touch: {TouchFill::Never, TouchFill::Queue, TouchFill::Always}) {
            if (to_string(touch) == name) {
                return touch;
            }
        }
        return std::nullopt;
    }
}

template<>
struct std::formatter<scoof::sim::TouchFill>: scoof::NameFormatter<scoof::sim::TouchFill> {};
