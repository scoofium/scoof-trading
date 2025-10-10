#include "Candles.h"

#include <ranges>
#include <ostream>

#include "utils/Timestamp.h"

namespace core::algo {
    void Candles::reverse(const std::size_t size) {
        m_timestamps.reserve(size);
        m_open_prices.reserve(size);
        m_high_prices.reserve(size);
        m_low_prices.reserve(size);
        m_close_prices.reserve(size);
        m_volume.reserve(size);
    }

    void Candles::add_candle(const std::chrono::milliseconds timestamp, const double open_price, const double high_price, const double low_price, const double close_price, const double volume) {
        m_timestamps.push_back(timestamp);
        m_open_prices.push_back(open_price);
        m_high_prices.push_back(high_price);
        m_low_prices.push_back(low_price);
        m_close_prices.push_back(close_price);
        m_volume.push_back(volume);
    }

    void Candles::to_csv(std::ostream &os) const {
        os << "timestamp,open_price,high_price,low_price,close_price,volume" << std::endl;
        for (const auto idx: std::ranges::iota_view{0LU, m_timestamps.size()}) {
            const auto str = timestamp::timestamp_to_string(m_timestamps[idx]);
            os << str << ",";
            os << m_open_prices[idx] << ",";
            os << m_high_prices[idx] << ",";
            os << m_low_prices[idx] << ",";
            os << m_close_prices[idx] << ",";
            os << m_volume[idx] << ",";
            os << std::endl;
        }
    }
}
