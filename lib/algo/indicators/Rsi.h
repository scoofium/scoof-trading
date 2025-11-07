#pragma once

#include <span>

namespace core::indicator {
    class Rsi final {
    public:
        static double eval(std::span<double const> dataframe) noexcept;
    };
}