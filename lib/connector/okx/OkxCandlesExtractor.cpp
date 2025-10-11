#include "OkxCandlesExtractor.h"

#include "utils/Error.h"

namespace core::okx {
    static std::time_t get_long_element(const boost::json::value& str) {
        return std::strtoll(str.as_string().c_str(), nullptr, 10);
    }

    static std::double_t get_double_element(const boost::json::value& str) {
        return std::strtod(str.as_string().c_str(), nullptr);
    }

    void OkxCandlesExtractor::extract(const std::string_view message) {
        const auto json = boost::json::parse(message);
        assertion(json.is_object(), "invariant");
        const auto& js_object = json.as_object();
        if (!js_object.contains("data")) {
            throw std::runtime_error(message.data());
        }
        assertion(js_object.contains("data"), "invariant");
        const auto& data = js_object.at("data");
        assertion(data.is_array(), "invariant");
        m_candles.reverse(m_candles.size()+data.as_array().size());

        extract_from_array(data);
    }

    algo::Candles OkxCandlesExtractor::final() noexcept {
#ifndef NDEBUG
        // Must be sorted
        for (size_t i = 1; i < m_candles.size(); ++i) {
            assertion(m_candles.timestamp(i) < m_candles.timestamp(i-1), "must be sorted");
        }
#endif
        return std::move(m_candles);
    }

    void OkxCandlesExtractor::extract_from_array(const boost::json::value &array) {
        for (const auto& candle: array.as_array()) {
            const auto& ohlc = candle.as_array();
            const auto timestamp = get_long_element(ohlc[0]);
            const auto open_price = get_double_element(ohlc[1]);
            const auto high_price = get_double_element(ohlc[2]);
            const auto low_price = get_double_element(ohlc[3]);
            const auto close_price = get_double_element(ohlc[4]);
            const auto volume = get_double_element(ohlc[5]);

            m_candles.add_candle(std::chrono::milliseconds(timestamp), open_price, high_price, low_price, close_price, volume);
        }
    }
}
