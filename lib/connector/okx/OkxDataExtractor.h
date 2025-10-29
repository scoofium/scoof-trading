#pragma once

#include <expected>
#include <boost/json.hpp>

#include "OkxError.h"
#include "algo/StockMessages.h"
#include "algo/candle/Candles.h"

namespace core::okx::extractor {
    /** *
     * Extractors for Okx REST API responses
     * https://www.okx.com/docs-v5/en/
     */
    class CommonExtractor {
    protected:
        static std::expected<boost::json::array const*, OkxError> get_data(const boost::json::value &json);
    };

    class OkxCandleExtractor final: public CommonExtractor {
    public:
        explicit OkxCandleExtractor(const std::chrono::milliseconds start) noexcept:
            m_start(start) {}

        std::expected<std::chrono::milliseconds, OkxError> extract(const boost::json::value& json);

        [[nodiscard]]
        std::size_t size() const noexcept {
            return m_candles.size();
        }

        algo::Candles final() noexcept;

    private:
        std::expected<std::chrono::milliseconds, OkxError> extract_data(const boost::json::array *data_ptr);

        void extract_from_array(const boost::json::value &array);

        [[nodiscard]]
        std::chrono::milliseconds latest_timestamp() const noexcept;

        algo::Candles m_candles;
        std::chrono::milliseconds m_start;
    };

    class SystemTimeExtractor final: public CommonExtractor {
    public:
        static std::expected<algo::SystemTime, OkxError> extract(const boost::json::value& json);

    private:
        static std::expected<algo::SystemTime, OkxError> extract_data(const boost::json::array* data_ptr);
    };

    class BalanceExtractor final: public CommonExtractor {
    public:
        static std::expected<algo::Balance, OkxError> extract(const boost::json::value& json);
    };

    class AccountBalanceExtractor final: public CommonExtractor {
    public:
        static std::expected<algo::AccountBalance, OkxError> extract(const boost::json::value& json) {
            return get_data(json)
                .and_then(get_details)
                .and_then(extract_data);
        }

    private:
        static std::expected<boost::json::array const*, OkxError> get_details(boost::json::array const *json);

        static std::expected<algo::AccountBalance, OkxError> extract_data(const boost::json::array* details_ptr);
    };

    class PendingOrdersExtractor final: public CommonExtractor {
    public:
        static std::expected<std::vector<algo::Order>, OkxError> extract(const boost::json::value& json);

    private:
        static std::expected<std::vector<algo::Order>, OkxError> extract_data(const boost::json::array* data_ptr);
    };

    class PlaceOrderExtractor final: public CommonExtractor {
    public:
        static std::expected<std::size_t, OkxError> extract(const boost::json::value& json) {
            return get_data(json).and_then(extract_data);
        }

    private:
        static std::expected<std::size_t, OkxError> extract_data(const boost::json::array* data_ptr);
    };

    class OrderDetailsExtractor final: public CommonExtractor {
    public:
        static std::expected<algo::OrderState, OkxError> extract(const boost::json::value& json) {
            return get_data(json).and_then(extract_data);
        }

    private:
        static std::expected<algo::OrderState, OkxError> extract_data(const boost::json::array* data_ptr);
    };

    class TickerExtractor final: public CommonExtractor {
    public:
        static std::expected<algo::Ticker, OkxError> extract(const boost::json::value& json) {
            return get_data(json).and_then(extract_data);
        }

    private:
        static std::expected<algo::Ticker, OkxError> extract_data(const boost::json::array* data_ptr);
    };

    class CancelOrderExtractor final: public CommonExtractor {
    public:
        static std::expected<std::size_t, OkxError> extract(const boost::json::value& json) {
            return get_data(json).and_then(extract_data);
        }

    private:
        static std::expected<std::size_t, OkxError> extract_data(const boost::json::array* data_ptr);
    };
}