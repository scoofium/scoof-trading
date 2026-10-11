#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

    // A snapshot replaces what was known of the topic; a delta changes it.
    enum class UpdateType: std::uint8_t {
        Snapshot,
        Delta
    };

    constexpr auto enum_names(UpdateType) noexcept {
        return std::to_array<std::string_view>({"snapshot", "delta"});
    }
}
