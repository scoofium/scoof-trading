#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace scoof::bybit {
    // The product line: which WebSocket endpoint a public topic is on, and what a private
    // update is about.
    enum class Category: std::uint8_t {
        Spot,
        Linear,
        Inverse,
        Option
    };

    constexpr auto enum_names(Category) noexcept {
        return std::to_array<std::string_view>({"spot", "linear", "inverse", "option"});
    }

    [[nodiscard]]
    constexpr std::string_view to_string(const Category value) noexcept {
        return enum_names(value)[static_cast<std::size_t>(value)];
    }
}
