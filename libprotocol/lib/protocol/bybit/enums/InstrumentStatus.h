#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

    // Where an instrument is in its life: only a Trading one takes orders.
    enum class InstrumentStatus: std::uint8_t {
        PreLaunch,
        Trading,
        Delivering, // a dated future or an option settling at expiry
        Closed
    };

    constexpr auto enum_names(InstrumentStatus) noexcept {
        return std::to_array<std::string_view>({"PreLaunch", "Trading", "Delivering", "Closed"});
    }
}
