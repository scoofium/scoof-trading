#include "BybitDataExtractor.h"

#include "utils/Error.h"

namespace core::bybit::extractor {
    static std::time_t to_time(const boost::json::value& val) {
        if (val.is_string()) {
            return std::strtoll(val.as_string().c_str(), nullptr, 10);
        }
        if (val.is_int64()) {
            return val.as_int64();
        }
        die("expected string or int64 for timestamp");
    }

    static std::double_t to_double(const boost::json::value& val) {
        if (val.is_string()) {
            return std::strtod(val.as_string().c_str(), nullptr);
        }
        if (val.is_double()) {
            return val.as_double();
        }
        if (val.is_int64()) {
            return static_cast<double>(val.as_int64());
        }
        die("expected string, double or int64");
    }

    static std::size_t to_uint(const boost::json::value& val) {
        if (val.is_string()) {
            return std::strtoul(val.as_string().c_str(), nullptr, 10);
        }
        if (val.is_uint64()) {
            return val.as_uint64();
        }
        if (val.is_int64()) {
            return static_cast<std::size_t>(val.as_int64());
        }
        die("expected string or uint64");
    }

    // Convert Bybit instrument format (e.g. "BTCEUR") to internal format (e.g. "BTC-EUR")
    static std::optional<algo::Instrument> bybit_to_instrument(const std::string_view symbol) {
        // Bybit uses formats like BTCEUR, BTCUSDT
        if (symbol == "BTCEUR") return algo::Instrument::BTC_EUR;
        if (symbol == "ETHEUR") return algo::Instrument::ETH_EUR;
        return std::nullopt;
    }

    // Convert internal instrument to Bybit format
    static std::string_view instrument_to_bybit(const algo::Instrument inst) {
        switch (inst) {
            case algo::Instrument::BTC_EUR: return "BTCEUR";
            case algo::Instrument::ETH_EUR: return "ETHEUR";
            default: std::unreachable();
        }
    }

    std::expected<boost::json::object const *, BybitError> CommonExtractor::get_result(const boost::json::value &json) {
        assertion(json.is_object(), "invariant");
        const auto& obj = json.as_object();

        if (const auto code_opt = obj.try_at("retCode"); code_opt.has_value()) {
            if (const auto code = to_uint(code_opt.value()); code != 0) {
                return std::unexpected(BybitError(code));
            }
        }
        if (const auto result_opt = obj.try_at("result"); result_opt.has_value()) {
            return &result_opt.value().as_object();
        }
        die("internal error in message parsing: no result field");
    }

    std::expected<boost::json::array const *, BybitError> CommonExtractor::get_list(const boost::json::value &json) {
        assertion(json.is_object(), "invariant");
        const auto& obj = json.as_object();

        if (const auto code_opt = obj.try_at("retCode"); code_opt.has_value()) {
            if (const auto code = to_uint(code_opt.value()); code != 0) {
                return std::unexpected(BybitError(code));
            }
        }
        if (const auto result_opt = obj.try_at("result"); result_opt.has_value()) {
            const auto& result = result_opt.value().as_object();
            if (const auto list_opt = result.try_at("list"); list_opt.has_value()) {
                return &list_opt.value().as_array();
            }
        }
        die("internal error in message parsing: no list field");
    }

    std::expected<std::chrono::milliseconds, BybitError> BybitCandleExtractor::extract(const boost::json::value& json) {
        const auto fn = [&](const auto* data_ptr) {
            return extract_data(data_ptr);
        };

        return get_list(json).and_then(fn);
    }

    algo::Candles BybitCandleExtractor::final() noexcept {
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

    std::expected<std::chrono::milliseconds, BybitError> BybitCandleExtractor::extract_data(const boost::json::array *data_ptr) {
        const auto& data = *data_ptr;
        m_candles.reverse(m_candles.size()+data.size());
        extract_from_array(data);
        return latest_timestamp();
    }

    void BybitCandleExtractor::extract_from_array(const boost::json::array &array) {
        // Bybit returns candles in descending order (newest first), so we reverse
        for (auto idx = array.size()-1; idx != static_cast<std::size_t>(-1); --idx) {
            const auto& candle = array.at(idx);
            const auto& ohlc = candle.as_array();
            // Bybit kline format: [startTime, open, high, low, close, volume, turnover]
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

    std::chrono::milliseconds BybitCandleExtractor::latest_timestamp() const noexcept {
        if (m_candles.empty()) {
            return m_start;
        }

        return m_candles.timestamp(m_candles.size()-1);
    }

    std::expected<algo::Balance, BybitError> BalanceExtractor::extract(const boost::json::value &json) {
        const auto result_opt = get_result(json);
        if (!result_opt.has_value()) {
            return std::unexpected(result_opt.error());
        }
        const auto& result = *result_opt.value();

        // Bybit unified account balance structure
        if (const auto list_opt = result.try_at("list"); list_opt.has_value()) {
            const auto& list = list_opt.value().as_array();
            if (!list.empty()) {
                const auto& account = list[0].as_object();
                if (const auto coin_opt = account.try_at("coin"); coin_opt.has_value()) {
                    const auto& coins = coin_opt.value().as_array();
                    if (!coins.empty()) {
                        const auto& coin = coins[0].as_object();
                        const auto balance = to_double(coin.at("walletBalance"));
                        const auto locked = to_double(coin.at("locked"));
                        const auto available = to_double(coin.at("availableToWithdraw"));
                        return algo::Balance(balance, locked, available);
                    }
                }
            }
        }

        return algo::Balance(0.0, 0.0, 0.0);
    }

    std::expected<algo::AccountBalance, BybitError> AccountBalanceExtractor::extract(const boost::json::value& json) {
        const auto fn = [](const auto* result_ptr) {
            return extract_data(result_ptr, "");
        };
        return get_result(json).and_then(fn);
    }

    std::expected<algo::AccountBalance, BybitError> AccountBalanceExtractor::extract_data(const boost::json::object* result_ptr, std::string_view) {
        const auto& result = *result_ptr;

        if (const auto list_opt = result.try_at("list"); list_opt.has_value()) {
            const auto& list = list_opt.value().as_array();
            if (!list.empty()) {
                const auto& account = list[0].as_object();
                const auto totalEq = to_double(account.at("totalEquity"));
                const auto available = to_double(account.at("totalAvailableBalance"));
                const auto frozen = totalEq - available;
                return algo::AccountBalance(totalEq, frozen, available);
            }
        }

        return algo::AccountBalance(0.0, 0.0, 0.0);
    }

    std::expected<std::vector<algo::Order>, BybitError> PendingOrdersExtractor::extract(const boost::json::value &json) {
        return get_list(json).and_then(extract_data);
    }

    std::expected<std::vector<algo::Order>, BybitError> PendingOrdersExtractor::extract_data(const boost::json::array *data_ptr) {
        const auto& data = *data_ptr;

        std::vector<algo::Order> orders;
        orders.reserve(data.size());
        for (const auto& order_val: data) {
            const auto& order = order_val.as_object();
            const auto ordId = to_uint(order.at("orderId"));
            const auto price = to_double(order.at("price"));
            const auto amount = to_double(order.at("qty"));
            const auto symbol = order.at("symbol").as_string();
            const auto instrument = bybit_to_instrument(symbol);
            if (!instrument.has_value()) {
                continue; // Skip unknown instruments
            }

            const auto side = order.at("side").as_string();
            const auto order_type = (side == "Buy") ? algo::OrderType::BUY : algo::OrderType::SELL;

            orders.push_back(algo::Order(amount, price, ordId, instrument.value(), order_type));
        }

        return orders;
    }

    std::expected<std::size_t, BybitError> PlaceOrderExtractor::extract(const boost::json::value& json) {
        return get_result(json).and_then(extract_data);
    }

    std::expected<std::size_t, BybitError> PlaceOrderExtractor::extract_data(const boost::json::object* result_ptr) {
        const auto& result = *result_ptr;
        assertion(result.contains("orderId"), "invariant");
        const auto& ordId = result.at("orderId");
        return to_uint(ordId);
    }

    std::expected<algo::OrderState, BybitError> OrderDetailsExtractor::extract(const boost::json::value& json) {
        return get_list(json).and_then(extract_data);
    }

    std::expected<algo::OrderState, BybitError> OrderDetailsExtractor::extract_data(const boost::json::array* data_ptr) {
        const auto& data = *data_ptr;
        assertion(data.size() >= 1, "invariant");
        const auto& order = data[0].as_object();
        assertion(order.contains("orderStatus"), "invariant");

        const auto& status = order.at("orderStatus").as_string();
        // Bybit order statuses: New, PartiallyFilled, Filled, Cancelled, Rejected, etc.
        if (status == "New") return algo::OrderState::Live;
        if (status == "PartiallyFilled") return algo::OrderState::Partially_filled;
        if (status == "Filled") return algo::OrderState::Filled;
        if (status == "Cancelled") return algo::OrderState::Canceled;
        if (status == "Rejected") return algo::OrderState::Canceled;
        return algo::OrderState::Canceled;
    }

    std::expected<algo::Ticker, BybitError> TickerExtractor::extract(const boost::json::value& json) {
        return get_list(json).and_then(extract_data);
    }

    std::expected<algo::Ticker, BybitError> TickerExtractor::extract_data(const boost::json::array* data_ptr) {
        const auto& data = *data_ptr;
        assertion(data.size() >= 1, "invariant");
        const auto& ticker = data[0].as_object();

        const auto askPrice = to_double(ticker.at("ask1Price"));
        const auto askSize = to_double(ticker.at("ask1Size"));
        const auto bidPrice = to_double(ticker.at("bid1Price"));
        const auto bidSize = to_double(ticker.at("bid1Size"));

        // Bybit doesn't provide timestamp in ticker, use 0 or current time
        std::time_t ts = 0;

        const auto symbol = ticker.at("symbol").as_string();
        const auto instId = bybit_to_instrument(symbol);

        return algo::Ticker{askPrice, askSize, bidPrice, bidSize, ts, instId.value_or(algo::Instrument::BTC_EUR)};
    }

    std::expected<std::size_t, BybitError> CancelOrderExtractor::extract(const boost::json::value& json) {
        return get_result(json).and_then(extract_data);
    }

    std::expected<std::size_t, BybitError> CancelOrderExtractor::extract_data(const boost::json::object* result_ptr) {
        const auto& result = *result_ptr;
        assertion(result.contains("orderId"), "invariant");
        const auto& ordId = result.at("orderId");
        return to_uint(ordId);
    }

    std::expected<algo::SystemTime, BybitError> SystemTimeExtractor::extract_data(const boost::json::object* result_ptr) {
        const auto& result = *result_ptr;
        assertion(result.contains("timeSecond"), "invariant");
        const auto ts = to_uint(result.at("timeSecond")) * 1000; // Convert to milliseconds
        return algo::SystemTime(ts);
    }

    std::expected<algo::SystemTime, BybitError> SystemTimeExtractor::extract(const boost::json::value &json) {
        return get_result(json).and_then(extract_data);
    }
}
