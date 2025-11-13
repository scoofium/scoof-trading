#pragma once

#include <span>

namespace core::indicator {
    class MinusDI final { //TODO code duplication
    public:
        static double eval(std::span<double const> high, std::span<double const> low, std::span<double const> close) noexcept;
    };
}