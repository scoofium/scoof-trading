#pragma once

#include <span>

namespace core::indicator {
    class ADX final { //TODO code duplication
    public:
        // Note: ADX requires High/Low/Close. Here, the second argument is treated as Low.
        static double eval(std::span<double const> high, std::span<double const> low, std::span<double const> close) noexcept;
    };
}