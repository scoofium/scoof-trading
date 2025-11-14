#pragma once
#include <cstddef>
#include <cstdint>

namespace core::indicator {
    class Indicator {
    public:
        explicit Indicator(const std::int32_t opt_time_period) noexcept:
            m_opt_time_period{opt_time_period} {}

    protected:
        std::int32_t m_opt_time_period;
    };
}
