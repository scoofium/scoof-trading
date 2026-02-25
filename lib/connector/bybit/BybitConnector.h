#pragma once
#include <expected>

#include "BybitError.h"
#include "algo/Currency.h"
#include "algo/StockMessages.h"
#include "algo/candle/Candles.h"
#include "connector/Credentials.h"
#include "net/HttpClient.h"


namespace core::bybit {
    /** *
     * Bybit REST API V5 async client
     * https://bybit-exchange.github.io/docs/v5/intro
     */
    class BybitConnector final {
        using executor_with_default = HttpClient::executor_with_default;
        using tcp_stream = HttpClient::tcp_stream;
        using ssl_stream = HttpClient::ssl_stream;
        using str_response = HttpClient::str_response;

        explicit BybitConnector(HttpClient&& session, const Credentials& credentials, boost::asio::io_context& ioc, algo::TradingMode mode);

    public:
        /**
        * Get server time
        * Query Bybit server time.
        * https://bybit-exchange.github.io/docs/v5/market/time
        */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::SystemTime, BybitError>> system_time();

        /**
         * Get instruments info
         * Query a list of instruments with trading rules.
         * https://bybit-exchange.github.io/docs/v5/market/instrument
         */
        [[nodiscard]]
        boost::asio::awaitable<boost::json::value> instruments(std::string_view category);

        /**
         * GET / Kline (candlestick)
         * Query historical kline data.
         * https://bybit-exchange.github.io/docs/v5/market/kline
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::Candles, BybitError>> history_candles(algo::Instrument instId, algo::TimeBar bar, std::chrono::milliseconds now, std::chrono::milliseconds diff);

        [[nodiscard]]
        boost::asio::awaitable<boost::json::value> candles(algo::Instrument instId);

        /**
         * Get wallet balance
         * Obtain wallet balance info.
         * https://bybit-exchange.github.io/docs/v5/account/wallet-balance
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::Balance, BybitError>> balance(algo::Currency ccy);

        /**
         * Get account balance
         * Query unified account balance.
         * https://bybit-exchange.github.io/docs/v5/account/wallet-balance
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::AccountBalance, BybitError>> account_balance(std::string_view ccy);

        /**
         * GET / Open Orders
         * Query unfilled or partially filled orders in real-time.
         * https://bybit-exchange.github.io/docs/v5/order/open-order
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<std::vector<algo::Order>, BybitError>> orders_pending();

        /**
         * Place order
         * This endpoint supports to create an order for spot trading.
         * https://bybit-exchange.github.io/docs/v5/order/create-order
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::Order, BybitError>> place_order(algo::Instrument instId, algo::OrderType type, double amount, double price);

        /**
         * POST / Cancel order
         * Cancel an open order.
         * https://bybit-exchange.github.io/docs/v5/order/cancel-order
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<std::size_t, BybitError>> cancel_order(algo::Instrument instId, std::size_t orderId);

        /*
         * GET / Order details
         * Query order details.
         * https://bybit-exchange.github.io/docs/v5/order/open-order
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::OrderState, BybitError>> order_details(algo::Instrument instId, std::size_t ordId);

        /*
         * GET / Ticker
         * Query the latest price snapshot.
         * https://bybit-exchange.github.io/docs/v5/market/tickers
         */
        [[nodiscard]]
        boost::asio::awaitable<std::expected<algo::Ticker, BybitError>> ticker(algo::Instrument instId);

        [[nodiscard]]
        boost::asio::awaitable<boost::json::value> orders_history(std::string_view category);

        [[nodiscard]]
        static boost::asio::awaitable<BybitConnector> create_connection(algo::TradingMode mode, const Credentials& credentials, boost::asio::io_context& ioc);

    private:
        [[nodiscard]]
        HttpClient::str_request prepare_get_request(const std::string &url, const std::string& req) const;
        HttpClient::str_request prepare_post_request(std::string_view url, std::string&& body) const;
        void prepare_credentials(HttpClient::str_request& http_req, const std::string &timestamp, const std::string& signature) const;

        [[nodiscard]]
        static std::string_view instrument_to_symbol(algo::Instrument inst);

        [[nodiscard]]
        static std::string interval_to_string(algo::TimeBar bar);

        HttpClient m_session;
        const Credentials& m_credentials;
        boost::asio::io_context& m_ioc;
        algo::TradingMode m_mode;

        static constexpr std::string_view RECV_WINDOW = "5000";
    };
}
