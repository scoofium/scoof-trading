#include "OkxDataExtractor.h"

#include "utils/Error.h"

namespace core::okx {
    static std::time_t get_long_element(const boost::json::value& str) {
        return std::strtoll(str.as_string().c_str(), nullptr, 10);
    }

    static std::double_t get_double_element(const boost::json::value& str) {
        return std::strtod(str.as_string().c_str(), nullptr);
    }

    static std::size_t to_uint(const std::string_view str) {
        return std::strtoul(str.data(), nullptr, 10);
    }

    std::expected<boost::json::array const *, OkxError> CommonExtractor::get_data(const boost::json::value &json) {
        assertion(json.is_object(), "invariant");
        const auto& obj = json.as_object();

        if (const auto code_opt = obj.try_at("code"); code_opt.has_value()) {
            if (const auto code = to_uint(code_opt.value().as_string()); code != 0) {
                return std::unexpected(OkxError(code));
            }
        }
        if (const auto msg_opt = obj.try_at("data"); msg_opt.has_value()) {
            return & msg_opt.value().as_array();
        }
        die("internal error in message parsing");
    }

    std::expected<std::chrono::milliseconds, OkxError> OkxCandleExtractor::extract(const boost::json::value& json) {
        const auto fn = [&](const auto* data_ptr) {
            return extract_data(data_ptr);
        };

        return get_data(json).and_then(fn);
    }

    algo::Candles OkxCandleExtractor::final() noexcept {
#ifndef NDEBUG
        // Must be sorted
        for (size_t i = 1; i < m_candles.size(); ++i) {
            assertion(m_candles.timestamp(i) < m_candles.timestamp(i-1), "must be sorted");
        }
#endif
        return std::move(m_candles);
    }

    std::expected<std::chrono::milliseconds, OkxError> OkxCandleExtractor::extract_data(const boost::json::array *data_ptr) {
        const auto& data = *data_ptr;
        m_candles.reverse(m_candles.size()+data.size());
        extract_from_array(data);
        return latest_timestamp();
    }

    void OkxCandleExtractor::extract_from_array(const boost::json::value &array) {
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

    std::expected<Balance, OkxError> BalanceExtractor::extract(const boost::json::value &json) {
        const auto& data_opt = get_data(json);
        if (!data_opt.has_value()) {
            return std::unexpected(data_opt.error());
        }
        const auto& data = *data_opt.value();

        assertion(data[0].is_object(), "invariant");
        assertion(data[0].as_object().contains("bal"), "invariant");
        const auto& bal = data[0].as_object().at("bal");
        assertion(bal.is_string(), "invariant");
        const auto res = std::strtod(bal.as_string().c_str(), nullptr);

        assertion(data[0].as_object().contains("frozenBal"), "invariant");
        const auto& frozen = data[0].as_object().at("frozenBal");
        assertion(frozen.is_string(), "invariant");
        const auto frozen_res = std::strtod(frozen.as_string().c_str(), nullptr);

        assertion(data[0].as_object().contains("availBal"), "invariant");
        const auto& avail = data[0].as_object().at("availBal");
        assertion(avail.is_string(), "invariant");
        const auto avail_res = std::strtod(avail.as_string().c_str(), nullptr);

        return Balance(res, frozen_res, avail_res);
    }

    std::expected<SystemTime, OkxError> SystemTimeExtractor::extract_data(const boost::json::array *data_ptr) {
        const auto& data = *data_ptr;
        assertion(data.size() == 1, "invariant");
        assertion(data[0].is_object(), "invariant");
        assertion(data[0].as_object().contains("ts"), "invariant");
        const auto& ts = data[0].as_object().at("ts");

        assertion(ts.is_string(), "invariant");
        const auto res = std::strtol(ts.as_string().c_str(), nullptr, 10);
        return SystemTime(res);
    }

    std::expected<SystemTime, OkxError> SystemTimeExtractor::extract(const boost::json::value &json) {
        return get_data(json).and_then(extract_data);
    }
}
