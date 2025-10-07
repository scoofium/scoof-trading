#pragma once

#include <vector>
#include <iosfwd>

namespace core::algo {

    class Candles final {
    public:
        void reverse(std::size_t size);

        void add_candle(std::size_t timestamp, double open_price, double high_price, double low_price, double close_price, double volume);

        void to_csv(std::ostream& os) const;

    private:
        std::vector<std::size_t> m_timestamps;
        std::vector<double> m_open_prices;
        std::vector<double> m_high_prices;
        std::vector<double> m_low_prices;
        std::vector<double> m_close_prices;
        std::vector<double> m_volume;
    };
}