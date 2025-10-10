#pragma once
#include "OkxMessages.h"
#include "algo/Candles.h"
#include "net/HttpClient.h"


namespace core::okx {
    class OkxConnector final {
        using executor_with_default = HttpClient::executor_with_default;
        using tcp_stream = HttpClient::tcp_stream;
        using ssl_stream = HttpClient::ssl_stream;
        using str_response = HttpClient::str_response;

    public:
        explicit OkxConnector(HttpClient& session, std::string_view secret_key, std::string_view api_key, std::string_view passphrase) noexcept:
            m_session(session),
            m_secret_key(secret_key),
            m_api_key(api_key),
            m_passphrase(passphrase) {}

        /**
        * Get system time
        * Retrieve API server time.
        * https://my.okx.com/docs-v5/en/#public-data-rest-api-get-system-time
        */
        [[nodiscard]]
        boost::asio::awaitable<SystemTime> system_time() const;

        /**
         * Get instruments
         * Retrieve a list of instruments with open contracts.
         * https://my.okx.com/docs-v5/en/#public-data-rest-api-get-instruments
         */
        [[nodiscard]]
        boost::asio::awaitable<boost::json::value> instruments(std::string_view instType) const;

        /**
         * Get currencies
         * Retrieve a list of all currencies available which are related to the current account's KYC entity.
         * https://www.okx.com/docs-v5/en/#funding-account-rest-api-get-currencies
         */
        [[nodiscard]]
        boost::asio::awaitable<boost::json::value> currencies(std::string_view instType) const;

        /**
         * GET / Candlesticks history
         * Retrieve history candlestick charts from recent years(It is last 3 months supported for 1s candlestick).
         * https://www.okx.com/docs-v5/en/#order-book-trading-market-data-get-candlesticks
         */
        [[nodiscard]]
        boost::asio::awaitable<algo::Candles> history_candles(std::string_view instId, std::chrono::milliseconds before) const;

    private:
        [[nodiscard]]
        HttpClient::str_request prepare_credentials(const std::string &req) const;

        HttpClient& m_session;
        std::string m_secret_key;
        std::string m_api_key;
        std::string m_passphrase;
    };
}
