#pragma once

#include <span>
#include <ta_func.h>

#include "utils/Error.h"

namespace core::indicator {
    class MinusDI final { //TODO code duplication
    public:
        static double eval(const std::span<double const> high,
                           const std::span<double const> low,
                           const std::span<double const> close) noexcept {
            // Keep allocations small and predictable; follow the style of other indicators.
            assertion(high.size() == low.size() && low.size() == close.size(), "MinusDI: input spans must have equal length");
            assertion(!high.empty(), "MinusDI: input spans must be non-empty");
            assertion(high.size() < 4096, "MinusDI: too many elements ({}), expected < 1024", high.size());

            TA_Real    out[4096];
            TA_Integer outBeg{};
            TA_Integer outNbElement{};

            const auto endIdx = static_cast<int>(high.size()) - 1;
            const auto retCode = TA_MINUS_DI(0, endIdx, high.data(), low.data(), close.data(), 20, &outBeg, &outNbElement, &out[0]);

            assertion(retCode == TA_SUCCESS, "TA_MINUS_DI failed with code {}", static_cast<int>(retCode));
            assertion(outNbElement > 0, "MinusDI: no output elements produced");
            return out[outNbElement - 1];
        }
    };
}