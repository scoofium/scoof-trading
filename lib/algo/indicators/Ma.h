#pragma once

#include <span>

#include "Indicator.h"

namespace core::indicator {
    class Ma final: public Indicator {
    public:
        explicit Ma(const std::int32_t opt_time) noexcept:
            Indicator(opt_time) {}

        [[nodiscard]]
        double eval(std::span<double const> dataframe) const noexcept;
    };
}
