#pragma once
#include "OkxConnector.h"
#include "algo/StockExchange.h"

namespace core::okx {
    class OkxStockExchange final: public algo::StockExchange<OkxStockExchange> {
        explicit OkxStockExchange(OkxConnector &&connector) noexcept:
            m_connector(std::move(connector)) {}

    protected:
        [[nodiscard]]
        boost::asio::awaitable<algo::Balance> balance_impl(std::string_view ccy);

        [[nodiscard]]
        boost::asio::awaitable<algo::OrderState> order_details_impl(algo::Instrument instId, std::size_t ordId);

        [[nodiscard]]
        boost::asio::awaitable<std::vector<algo::Order>> orders_pending_impl();

        [[nodiscard]]
        boost::asio::awaitable<algo::Ticker> ticker_impl(algo::Instrument instId);

        [[nodiscard]]
        boost::asio::awaitable<algo::Candles> candles_impl(algo::Instrument instId, algo::TimeBar bar, std::chrono::milliseconds before);

        [[nodiscard]]
        boost::asio::awaitable<algo::Order> place_order_impl(algo::Instrument instId, algo::OrderType type, double amount, double price);

    public:
        [[nodiscard]]
        static boost::asio::awaitable<OkxStockExchange> create_production_connection(const BridgeCredentials& credentials);

        [[nodiscard]]
        static boost::asio::awaitable<OkxStockExchange> create_demo_connection(const BridgeCredentials& credentials);

    private:
        friend class StockExchange;

        OkxConnector m_connector;
    };
}