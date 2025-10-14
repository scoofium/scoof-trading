#pragma once
#include <expected>

#include "OkxError.h"
#include "OkxMessages.h"
#include "algo/Candles.h"
#include "connector/BridgeCredentials.h"
#include "net/HttpClient.h"


namespace core::okx {
    enum class OkxMode: std::uint8_t {
        PROD,
        DEMO,
    };

    enum class OkxOrderType: std::uint8_t {
        BUY,
        SELL,
    };

    inline std::string_view to_string(const OkxOrderType type) noexcept {
        switch (type) {
            case OkxOrderType::BUY:  return "buy";
            case OkxOrderType::SELL: return "sell";
            default: std::unreachable();
        }
    }

    class OkxConnector final {
        using executor_with_default = HttpClient::executor_with_default;
        using tcp_stream = HttpClient::tcp_stream;
        using ssl_stream = HttpClient::ssl_stream;
        using str_response = HttpClient::str_response;

        explicit OkxConnector(HttpClient&& session, const BridgeCredentials& credentials, OkxMode mode);

    public:
        /**
        * Get system time
        * Retrieve API server time.
        * https://my.okx.com/docs-v5/en/#public-data-rest-api-get-system-time
        */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<SystemTime, OkxError>> system_time();

        /**
         * Get instruments
         * Retrieve a list of instruments with open contracts.
         * https://my.okx.com/docs-v5/en/#public-data-rest-api-get-instruments
         */
        [[nodiscard]]
        boost::asio::awaitable<boost::json::value> instruments(std::string_view instType);

        /**
         * Get currencies
         * Retrieve a list of all currencies available which are related to the current account's KYC entity.
         * https://www.okx.com/docs-v5/en/#funding-account-rest-api-get-currencies
         */
        [[nodiscard]]
        boost::asio::awaitable<boost::json::value> currencies(std::string_view instType);

        /**
         * GET / Candlesticks history
         * Retrieve history candlestick charts from recent years(It is last 3 months supported for 1s candlestick).
         * https://www.okx.com/docs-v5/en/#order-book-trading-market-data-get-candlesticks
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::Candles, OkxError>> history_candles(std::string_view instId, std::chrono::milliseconds before);

        /**
         * Get balance
         * Retrieve the funding account balances of all the assets and the amount that is available or on hold.
         * https://my.okx.com/docs-v5/en/#funding-account-rest-api-get-balance
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<Balance, OkxError>> balance(std::string_view ccy);

        [[nodiscard]]
        boost::asio::awaitable<std::expected<std::vector<Order>, OkxError>> orders_pending();

        /**
         * Place order
         * You can place an order only if you have sufficient funds.
         * https://my.okx.com/docs-v5/en/#order-book-trading-trade-post-place-order
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<Order, OkxError>> place_order(algo::Instrument instId, OkxOrderType type, double amount, double price);

        /*
         * GET / Order details
         * Retrieve order details.
         * https://my.okx.com/docs-v5/en/#order-book-trading-trade-get-order-details
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<OrderState, OkxError>> order_details(algo::Instrument instId, std::size_t ordId);

        /*
         * GET / Ticker
         * Retrieve the latest price snapshot, best bid/ask price, and trading volume in the last 24 hours. Best ask price may be lower than the best bid price during the pre-open period.
         * https://my.okx.com/docs-v5/en/#order-book-trading-market-data-get-ticker
         */
        [[nodiscard]]
        boost::asio::awaitable<boost::json::value> ticker(algo::Instrument instId);

        [[nodiscard]]
        boost::asio::awaitable<boost::json::value> orders_history(std::string_view instType);

        [[nodiscard]]
        static boost::asio::awaitable<OkxConnector> create_production_connection(const BridgeCredentials& credentials);

        [[nodiscard]]
        static boost::asio::awaitable<OkxConnector> create_demo_connection(const BridgeCredentials& credentials);

    private:
        [[nodiscard]]
        HttpClient::str_request prepare_get_request(const std::string &req) const;
        HttpClient::str_request prepare_post_request(std::string_view url, std::string&& body) const;
        void prepare_credentials(HttpClient::str_request& http_req, const std::string &timestamp, const std::string& signature) const;

        HttpClient m_session;
        const BridgeCredentials& m_credentials;
        OkxMode m_mode;
    };
}