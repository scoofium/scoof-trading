#pragma once

#include <span>

namespace core::indicator {
    class Ma final {
    public:
        static double eval(std::span<double const> dataframe) noexcept;
    };
}
