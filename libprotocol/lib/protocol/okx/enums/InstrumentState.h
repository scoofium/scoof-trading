#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::okx {
    using protocol::to_string;

    enum class InstrumentState: std::uint8_t {
        Live,
        Suspend,
        Preopen,
        Test
    };

    constexpr auto enum_names(InstrumentState) noexcept {
        return std::to_array<std::string_view>({"live", "suspend", "preopen", "test"});
    }
}
