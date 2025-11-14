#pragma once

#include <span>
#include "Indicator.h"

namespace core::indicator {
    class PlusDI final: public Indicator { //TODO code duplication
    public:
        explicit PlusDI(const std::int32_t opt_time) noexcept:
            Indicator(opt_time) {}

        [[nodiscard]]
        double eval(std::span<double const> high, std::span<double const> low, std::span<double const> close) const noexcept;
    };
}