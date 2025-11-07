#pragma once
#include <expected>

#include "OkxError.h"
#include "algo/Currency.h"
#include "algo/StockMessages.h"
#include "algo/candle/Candles.h"
#include "connector/Credentials.h"
#include "net/HttpClient.h"


namespace core::okx {
    /** *
     * Okx REST API async client
     * https://www.okx.com/docs-v5/en/
     */
    class OkxConnector final {
        using executor_with_default = HttpClient::executor_with_default;
        using tcp_stream = HttpClient::tcp_stream;
        using ssl_stream = HttpClient::ssl_stream;
        using str_response = HttpClient::str_response;

        explicit OkxConnector(HttpClient&& session, const Credentials& credentials, boost::asio::io_context& ioc, algo::TradingMode mode);

    public:
        /**
        * Get system time
        * Retrieve API server time.
        * https://my.okx.com/docs-v5/en/#public-data-rest-api-get-system-time
        */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::SystemTime, OkxError>> system_time();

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
        boost::asio::awaitable<std::expected<algo::Candles, OkxError>> history_candles(algo::Instrument instId, algo::TimeBar bar, std::chrono::milliseconds now, std::chrono::milliseconds diff);

        [[nodiscard]]
        boost::asio::awaitable<boost::json::value> candles(algo::Instrument instId);

        /**
         * Get balance
         * Retrieve the funding account balances of all the assets and the amount that is available or on hold.
         * https://my.okx.com/docs-v5/en/#funding-account-rest-api-get-balance
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::Balance, OkxError>> balance(algo::Currency ccy);

        /**
         * Get balance
         * Retrieve a list of assets (with non-zero balance), remaining balance, and available amount in the trading account.
         * https://my.okx.com/docs-v5/en/#trading-account-rest-api-get-balance
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::AccountBalance, OkxError>> account_balance(std::string_view ccy);

        /**
         * GET / Order List
         * Retrieve all incomplete orders under the current account.
         * https://www.okx.com/docs-v5/en/#order-book-trading-trade-get-order-list
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<std::vector<algo::Order>, OkxError>> orders_pending();

        /**
         * Place order
         * You can place an order only if you have sufficient funds.
         * https://my.okx.com/docs-v5/en/#order-book-trading-trade-post-place-order
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::Order, OkxError>> place_order(algo::Instrument instId, algo::OrderType type, double amount, double price);

        /**
         * POST / Cancel order
         * Cancel an incomplete order.
         * https://my.okx.com/docs-v5/en/#order-book-trading-trade-post-cancel-order
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<std::size_t, OkxError>> cancel_order(algo::Instrument instId, std::size_t orderId);

        /*
         * GET / Order details
         * Retrieve order details.
         * https://my.okx.com/docs-v5/en/#order-book-trading-trade-get-order-details
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::OrderState, OkxError>> order_details(algo::Instrument instId, std::size_t ordId);

        /*
         * GET / Ticker
         * Retrieve the latest price snapshot, best bid/ask price, and trading volume in the last 24 hours. Best ask price may be lower than the best bid price during the pre-open period.
         * https://my.okx.com/docs-v5/en/#order-book-trading-market-data-get-ticker
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::Ticker, OkxError>> ticker(algo::Instrument instId);

        [[nodiscard]]
        boost::asio::awaitable<boost::json::value> orders_history(std::string_view instType);

        [[nodiscard]]
        static boost::asio::awaitable<OkxConnector> create_connection(algo::TradingMode mode, const Credentials& credentials, boost::asio::io_context& ioc);

    private:
        [[nodiscard]]
        HttpClient::str_request prepare_get_request(const std::string &req) const;
        HttpClient::str_request prepare_post_request(std::string_view url, std::string&& body) const;
        void prepare_credentials(HttpClient::str_request& http_req, const std::string &timestamp, const std::string& signature) const;

        HttpClient m_session;
        const Credentials& m_credentials;
        boost::asio::io_context& m_ioc;
        algo::TradingMode m_mode;
    };
}