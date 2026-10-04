#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace scoof::okx {
    // The kind of instrument, as OKX groups them; also which instruments a private
    // channel covers.
    enum class InstType: std::uint8_t {
        Spot,
        Margin,
        Swap,
        Futures,
        Option
    };

    constexpr auto enum_names(InstType) noexcept {
        return std::to_array<std::string_view>({"SPOT", "MARGIN", "SWAP", "FUTURES", "OPTION"});
    }

    [[nodiscard]]
    constexpr std::string_view to_string(const InstType value) noexcept {
        return enum_names(value)[static_cast<std::size_t>(value)];
    }
}
