#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "engine/risk/RiskDenial.h"

namespace scoof {
    // What the risk engine has done, for monitoring.
    struct RiskStats final {
        std::uint64_t checked = 0;    // submits and modifies vetted
        std::uint64_t denied = 0;     // of those
        std::uint64_t loss_trips = 0; // times a loss limit made trading stricter
        std::array<std::uint64_t, RISK_DENIALS> by_reason{};

        [[nodiscard]]
        std::uint64_t denials(const RiskDenial reason) const noexcept {
            return by_reason[static_cast<std::size_t>(reason)];
        }
    };
}
