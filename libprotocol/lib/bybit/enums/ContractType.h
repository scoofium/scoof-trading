#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace scoof::bybit {
    // The kind of a linear or inverse contract.
    enum class ContractType: std::uint8_t {
        LinearPerpetual,
        LinearFutures,
        InversePerpetual,
        InverseFutures
    };

    constexpr auto enum_names(ContractType) noexcept {
        return std::to_array<std::string_view>({"LinearPerpetual", "LinearFutures", "InversePerpetual", "InverseFutures"});
    }
}
