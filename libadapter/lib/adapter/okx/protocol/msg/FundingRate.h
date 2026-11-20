#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "adapter/okx/protocol/enums/InstType.h"
#include "adapter/okx/protocol/msg/Push.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // A perpetual swap's funding, from channel "funding-rate", which OKX pushes every 30 to 90
    // seconds, changed or not. The rate is of the current period, charged at `funding_time`;
    // OKX gives it to 16 decimals, rounded here if it has more digits than a Decimal holds.
    // Fields OKX leaves empty, such as the next rate under its current formula, are absent.
    struct FundingRate final {
        std::optional<protocol::Decimal> funding_rate;
        std::chrono::milliseconds funding_time{};
        std::string inst_id;
        InstType inst_type = InstType::Swap;
        std::optional<protocol::Decimal> max_funding_rate;
        std::optional<protocol::Decimal> min_funding_rate;
        std::optional<protocol::Decimal> next_funding_rate;
        std::optional<std::chrono::milliseconds> next_funding_time;
        std::chrono::milliseconds ts{};
    };

    using FundingRateUpdate = Push<FundingRate>;
}
