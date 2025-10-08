#include "OkxCandlesExtractor.h"

namespace core::okx {
    algo::Candles OkxCandlesExtractor::extract(const std::string_view message) noexcept {
        const auto json = boost::json::parse(message);

        algo::Candles candles;
        assert(json.is_object());
        const auto& js_object = json.as_object();
        assert(js_object.contains("data"));
        const auto& data = js_object.at("data");
        assert(data.is_array());
        candles.reverse(data.as_array().size());

        for (const auto& candle : data.as_array()) {
            const auto& ohlc = candle.as_array();
            const auto timestamp = std::atoll(ohlc[0].as_string().c_str());
            const auto open_price = std::atof(ohlc[1].as_string().c_str());
            const auto high_price = std::atof(ohlc[2].as_string().c_str());
            const auto low_price = std::atof(ohlc[3].as_string().c_str());
            const auto close_price = std::atof(ohlc[4].as_string().c_str());
            const auto volume = std::atof(ohlc[5].as_string().c_str());

            candles.add_candle(timestamp, open_price, high_price, low_price, close_price, volume);
        }
        return candles;
    }
}