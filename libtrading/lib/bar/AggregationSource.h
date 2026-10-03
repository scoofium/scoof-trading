#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace scoof {
    // Where bars come from: a venue's own (External), or built here from quotes and trades (Internal).
    enum class AggregationSource: std::uint8_t {
        External,
        Internal,
    };

    namespace details {
        inline constexpr std::array<std::string_view, 2> AGGREGATION_SOURCE_NAMES{"EXTERNAL", "INTERNAL"};
    }

    [[nodiscard]]
    constexpr std::string_view to_string(const AggregationSource source) noexcept {
        return details::AGGREGATION_SOURCE_NAMES[static_cast<std::size_t>(source)];
    }
}
