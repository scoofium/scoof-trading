#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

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
