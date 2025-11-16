#include "OkxDataExtractor.h"

#include "utils/Error.h"

namespace core::okx::extractor {
    static std::time_t to_time(const boost::json::value& str) {
        assertion(str.is_string(), "expected str");
        return std::strtoll(str.as_string().c_str(), nullptr, 10);
    }

    static std::double_t to_double(const boost::json::value& str) {
        assertion(str.is_string(), "expected str");
        return std::strtod(str.as_string().c_str(), nullptr);
    }

    static std::size_t to_uint(const boost::json::value& str) {
        assertion(str.is_string(), "expected str");
        return std::strtoul(str.as_string().c_str(), nullptr, 10);
    }

    std::expected<boost::json::array const *, OkxError> CommonExtractor::get_data(const boost::json::value &json) {
        assertion(json.is_object(), "invariant");
        const auto& obj = json.as_object();

        if (const auto code_opt = obj.try_at("code"); code_opt.has_value()) {
            if (const auto code = to_uint(code_opt.value()); code != 0) {
                return std::unexpected(OkxError(code));
            }
        }
        if (const auto msg_opt = obj.try_at("data"); msg_opt.has_value()) {
            return &msg_opt.value().as_array();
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
        std::size_t diff{};
        if (m_candles.size() > 2) {
            diff = m_candles.timestamp(1).count() - m_candles.timestamp(0).count();
        }
        // Must be sorted
        for (size_t i = 1; i < m_candles.size(); ++i) {
            assertion(m_candles.timestamp(i) > m_candles.timestamp(i-1), "must be sorted");
            const auto actual = m_candles.timestamp(i).count() - m_candles.timestamp(i-1).count();
            assertion(actual == diff, "Must have the same interval: found={}, expected={}", actual, diff);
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
        for (auto idx = array.as_array().size()-1; idx != static_cast<std::size_t>(-1); --idx) {
            auto& candle = array.as_array().at(idx);
            const auto& ohlc = candle.as_array();
            const auto timestamp = to_time(ohlc[0]);
            const auto open_price = to_double(ohlc[1]);
            const auto high_price = to_double(ohlc[2]);
            const auto low_price = to_double(ohlc[3]);
            const auto close_price = to_double(ohlc[4]);
            const auto volume = to_double(ohlc[5]);

            const auto secs = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::milliseconds(timestamp));
            m_candles.add_candle(secs, open_price, high_price, low_price, close_price, volume);
        }
    }

    std::chrono::milliseconds OkxCandleExtractor::latest_timestamp() const noexcept {
        if (m_candles.empty()) {
            return m_start;
        }

        return m_candles.timestamp(m_candles.size()-1);
    }

    std::expected<algo::Balance, OkxError> BalanceExtractor::extract(const boost::json::value &json) {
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

        return algo::Balance(res, frozen_res, avail_res);
    }

    std::expected<boost::json::array const *, OkxError> AccountBalanceExtractor::get_details(boost::json::array const *json) {
        const auto& obj = json->at(0).as_object();
        if (const auto msg_opt = obj.try_at("details"); msg_opt.has_value()) {
            return &msg_opt.value().as_array();
        }
        die("internal error in message parsing");
    }

    std::expected<algo::AccountBalance, OkxError> AccountBalanceExtractor::extract_data(const boost::json::array *details_ptr) {
        const auto& data = details_ptr->at(0);

        const auto availBal = to_double(data.at("availBal"));
        const auto frozenBal = to_double(data.at("frozenBal"));
        const auto totalEq = to_double(data.at("eqUsd"));
        return algo::AccountBalance(totalEq, frozenBal, availBal);
    }

    std::expected<std::vector<algo::Order>, OkxError> PendingOrdersExtractor::extract(const boost::json::value &json) {
        return get_data(json).and_then(extract_data);
    }

    std::expected<std::vector<algo::Order>, OkxError> PendingOrdersExtractor::extract_data(const boost::json::array *data_ptr) {
        const auto& data = *data_ptr;

        std::vector<algo::Order> orders;
        orders.reserve(data.size());
        for (const auto& order_val: data) {
            const auto ordId = to_uint(order_val.at("ordId"));
            const auto price = to_double(order_val.at("px"));
            const auto amount = to_double(order_val.at("sz"));
            const auto instrument = algo::to_instrument(order_val.at("instId").as_string());
            const auto order_type = algo::to_order_type(order_val.at("side").as_string());

            orders.push_back(algo::Order(amount, price, ordId, instrument.value(), order_type));
        }

        return orders;
    }

    std::expected<std::size_t, OkxError> PlaceOrderExtractor::extract_data(const boost::json::array *data_ptr) {
        const auto& data = *data_ptr;
        assertion(data.size() == 1, "invariant");
        assertion(data[0].is_object(), "invariant");
        assertion(data[0].as_object().contains("ordId"), "invariant");
        const auto& ordId = data[0].as_object().at("ordId");
        assertion(ordId.is_string(), "invariant");
        return to_uint(ordId);
    }

    std::expected<algo::OrderState, OkxError> OrderDetailsExtractor::extract_data(const boost::json::array *data_ptr) {
        const auto& data = *data_ptr;
        assertion(data.size() == 1, "invariant");
        assertion(data[0].is_object(), "invariant");
        assertion(data[0].as_object().contains("state"), "invariant");

        const auto& ordId = data[0].as_object().at("state");
        assertion(ordId.is_string(), "invariant");
        return algo::to_order_state(ordId.as_string());
    }

    std::expected<algo::Ticker, OkxError> TickerExtractor::extract_data(const boost::json::array *data_ptr) {
        const auto& data = *data_ptr;
        assertion(data.size() == 1, "invariant");
        assertion(data[0].is_object(), "invariant");
        const auto& ticker = data[0].as_object();

        const auto price = to_double(ticker.at("askPx"));
        const auto amount = to_double(ticker.at("askSz"));

        const auto bidPrice = to_double(ticker.at("bidPx"));
        const auto bidSize = to_double(ticker.at("bidSz"));

        const auto ts = to_time(ticker.at("ts"));
        const auto instId = algo::to_instrument(ticker.at("instId").as_string());

        return algo::Ticker{price, amount, bidPrice, bidSize, ts, instId.value()};
    }

    std::expected<std::size_t, OkxError> CancelOrderExtractor::extract_data(const boost::json::array *data_ptr) {
        const auto& data = *data_ptr;
        assertion(data.size() == 1, "invariant");
        assertion(data[0].is_object(), "invariant");
        const auto& obj = data[0].as_object();

        const auto& ordId = obj.at("ordId");
        assertion(ordId.is_string(), "invariant");

        return to_uint(ordId);
    }

    std::expected<algo::SystemTime, OkxError> SystemTimeExtractor::extract_data(const boost::json::array *data_ptr) {
        const auto& data = *data_ptr;
        assertion(data.size() == 1, "invariant");
        assertion(data[0].is_object(), "invariant");
        assertion(data[0].as_object().contains("ts"), "invariant");
        const auto& ts = data[0].as_object().at("ts");

        const auto res = to_uint(ts);
        return algo::SystemTime(res);
    }

    std::expected<algo::SystemTime, OkxError> SystemTimeExtractor::extract(const boost::json::value &json) {
        return get_data(json).and_then(extract_data);
    }
}
