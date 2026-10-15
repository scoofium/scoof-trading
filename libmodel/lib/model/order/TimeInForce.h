#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof {
    // How long an order stays on the venue.
    enum class TimeInForce: std::uint8_t {
        GoodTillCancel,    // until filled or canceled
        ImmediateOrCancel, // what fills at once; the rest is canceled
        FillOrKill,        // all of it at once, or none
    };

    // Its name, for reports and logs: the abbreviation every venue uses.
    [[nodiscard]]
    constexpr std::string_view to_string(const TimeInForce time_in_force) noexcept {
        switch (time_in_force) {
            case TimeInForce::GoodTillCancel:    return "GTC";
            case TimeInForce::ImmediateOrCancel: return "IOC";
            case TimeInForce::FillOrKill:        return "FOK";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::TimeInForce>: scoof::NameFormatter<scoof::TimeInForce> {};
