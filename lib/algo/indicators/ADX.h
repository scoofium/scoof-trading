#pragma once

#include <span>
#include <ta_func.h>

#include "utils/Error.h"

namespace core::indicator {
    class ADX final { //TODO code duplication
    public:
        // Note: ADX requires High/Low/Close. Here, the second argument is treated as Low.
        static double eval(const std::span<double const> high,
                           const std::span<double const> low,
                           const std::span<double const> close) noexcept {
            // Keep allocations small and predictable; follow the style of other indicators.
            assertion(high.size() == low.size() && low.size() == close.size(), "ADX: input spans must have equal length");
            assertion(!high.empty(), "ADX: input spans must be non-empty");
            assertion(high.size() < 1024, "ADX: too many elements ({}), expected < 1024", high.size());

            TA_Real    out[1024];
            TA_Integer outBeg{};
            TA_Integer outNbElement{};

            const auto endIdx = static_cast<int>(high.size()) - 1;
            const auto retCode = TA_ADX(0, endIdx, high.data(), low.data(), close.data(), 20, &outBeg, &outNbElement, &out[0]);

            assertion(retCode == TA_SUCCESS, "TA_ADX failed with code {}", static_cast<int>(retCode));
            assertion(outNbElement > 0, "ADX: no output elements produced");
            return out[outNbElement - 1];
        }
    };
}