#pragma once

#include <span>

namespace core::indicator {
    class MinusDI final { //TODO code duplication
    public:
        static double eval(const std::span<double const> high,
                           const std::span<double const> low,
                           const std::span<double const> close) noexcept;
    };
}