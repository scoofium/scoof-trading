#pragma once

#include <span>

namespace core::indicator {
    class ADX final { //TODO code duplication
    public:
        // Note: ADX requires High/Low/Close. Here, the second argument is treated as Low.
        static double eval(const std::span<double const> high,
                           const std::span<double const> low,
                           const std::span<double const> close) noexcept;
    };
}