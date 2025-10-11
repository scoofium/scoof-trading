#pragma once
#include "OkxMessages.h"
#include "algo/Candles.h"
#include "connector/BridgeCredentials.h"
#include "net/HttpClient.h"


namespace core::okx {
    class OkxConnector final {
        using executor_with_default = HttpClient::executor_with_default;
        using tcp_stream = HttpClient::tcp_stream;
        using ssl_stream = HttpClient::ssl_stream;
        using str_response = HttpClient::str_response;

        explicit OkxConnector(HttpClient&& session, const BridgeCredentials& credentials);

    public:
        /**
        * Get system time
        * Retrieve API server time.
        * https://my.okx.com/docs-v5/en/#public-data-rest-api-get-system-time
        */
        [[nodiscard]]
        boost::asio::awaitable<SystemTime> system_time();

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
        boost::asio::awaitable<algo::Candles> history_candles(std::string_view instId, std::chrono::milliseconds before);

        [[nodiscard]]
        boost::asio::awaitable<Balance> balance(std::string_view ccy);

        [[nodiscard]]
        static boost::asio::awaitable<OkxConnector> create(const BridgeCredentials& credentials);

    private:
        [[nodiscard]]
        HttpClient::str_request prepare_credentials(const std::string &req) const;

        HttpClient m_session;
        const BridgeCredentials& m_credentials;
    };
}
