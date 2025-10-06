#pragma once
#include <vector>

namespace core::algo {
    class Candles final {
    public:

    private:
        std::vector<std::size_t> m_timestamps;
        std::vector<double> m_open_prices;
        std::vector<double> m_high_prices;
        std::vector<double> m_low_prices;
        std::vector<double> m_close_prices;
        std::vector<double> m_volume;
    };
}