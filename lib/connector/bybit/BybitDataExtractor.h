#pragma once

#include <expected>
#include <boost/json.hpp>

#include "BybitError.h"
#include "algo/StockMessages.h"
#include "algo/candle/Candles.h"

namespace core::bybit::extractor {
    /** *
     * Extractors for Bybit REST API V5 responses
     * https://bybit-exchange.github.io/docs/v5/intro
     */
    class CommonExtractor {
    protected:
        static std::expected<boost::json::object const*, BybitError> get_result(const boost::json::value &json);
        static std::expected<boost::json::array const*, BybitError> get_list(const boost::json::value &json);
    };

    class BybitCandleExtractor final: public CommonExtractor {
    public:
        explicit BybitCandleExtractor(const std::chrono::milliseconds start) noexcept:
            m_start(start) {}

        std::expected<std::chrono::milliseconds, BybitError> extract(const boost::json::value& json);

        [[nodiscard]]
        std::size_t size() const noexcept {
            return m_candles.size();
        }

        algo::Candles final() noexcept;

    private:
        std::expected<std::chrono::milliseconds, BybitError> extract_data(const boost::json::array *data_ptr);

        void extract_from_array(const boost::json::array &array);

        [[nodiscard]]
        std::chrono::milliseconds latest_timestamp() const noexcept;

        algo::Candles m_candles;
        std::chrono::milliseconds m_start;
    };

    class SystemTimeExtractor final: public CommonExtractor {
    public:
        static std::expected<algo::SystemTime, BybitError> extract(const boost::json::value& json);

    private:
        static std::expected<algo::SystemTime, BybitError> extract_data(const boost::json::object* result_ptr);
    };

    class BalanceExtractor final: public CommonExtractor {
    public:
        static std::expected<algo::Balance, BybitError> extract(const boost::json::value& json);
    };

    class AccountBalanceExtractor final: public CommonExtractor {
    public:
        static std::expected<algo::AccountBalance, BybitError> extract(const boost::json::value& json);

    private:
        static std::expected<algo::AccountBalance, BybitError> extract_data(const boost::json::object* result_ptr, std::string_view ccy);
    };

    class PendingOrdersExtractor final: public CommonExtractor {
    public:
        static std::expected<std::vector<algo::Order>, BybitError> extract(const boost::json::value& json);

    private:
        static std::expected<std::vector<algo::Order>, BybitError> extract_data(const boost::json::array* data_ptr);
    };

    class PlaceOrderExtractor final: public CommonExtractor {
    public:
        static std::expected<std::size_t, BybitError> extract(const boost::json::value& json);

    private:
        static std::expected<std::size_t, BybitError> extract_data(const boost::json::object* result_ptr);
    };

    class OrderDetailsExtractor final: public CommonExtractor {
    public:
        static std::expected<algo::OrderState, BybitError> extract(const boost::json::value& json);

    private:
        static std::expected<algo::OrderState, BybitError> extract_data(const boost::json::array* data_ptr);
    };

    class TickerExtractor final: public CommonExtractor {
    public:
        static std::expected<algo::Ticker, BybitError> extract(const boost::json::value& json);

    private:
        static std::expected<algo::Ticker, BybitError> extract_data(const boost::json::array* data_ptr);
    };

    class CancelOrderExtractor final: public CommonExtractor {
    public:
        static std::expected<std::size_t, BybitError> extract(const boost::json::value& json);

    private:
        static std::expected<std::size_t, BybitError> extract_data(const boost::json::object* result_ptr);
    };
}
