#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "tools/protocol/NamedEnum.h"

namespace scoof::binance {
    using protocol::to_string;

    // How long an order rests. GTX is post-only; RPI a retail price improvement order, which
    // only rests too; OTC is one only the user data stream names.
    enum class TimeInForce: std::uint8_t {
        Gtc,
        Ioc,
        Fok,
        Gtx,
        Gtd,
        Rpi,
        Otc
    };

    constexpr auto enum_names(TimeInForce) noexcept {
        return std::to_array<std::string_view>({"GTC", "IOC", "FOK", "GTX", "GTD", "RPI", "OTC"});
    }
}
