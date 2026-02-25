#pragma once
#include "BybitConnector.h"
#include "algo/StockExchange.h"

namespace core::bybit {
    class BybitStockExchange final: public algo::StockExchange<BybitStockExchange> {
        explicit BybitStockExchange(BybitConnector &&connector) noexcept:
            m_connector(std::move(connector)) {}

    protected:
        [[nodiscard]]
        std::chrono::milliseconds tick_impl();

        [[nodiscard]]
        boost::asio::awaitable<algo::Balance> balance_impl(algo::Currency ccy);

        [[nodiscard]]
        boost::asio::awaitable<algo::OrderState> order_details_impl(algo::Instrument instId, std::size_t ordId);

        [[nodiscard]]
        boost::asio::awaitable<std::vector<algo::Order>> orders_pending_impl();

        [[nodiscard]]
        boost::asio::awaitable<algo::Ticker> ticker_impl(algo::Instrument instId);

        [[nodiscard]]
        boost::asio::awaitable<algo::Candles> candles_impl(algo::Instrument instId, algo::TimeBar bar, std::chrono::milliseconds now, std::chrono::seconds diff);

        [[nodiscard]]
        boost::asio::awaitable<algo::Order> place_order_impl(std::unique_ptr<algo::CauseMessage>&& message, algo::Instrument instId, algo::OrderType type, double amount, double price);

        [[nodiscard]]
        boost::asio::awaitable<std::size_t> cancel_order_impl(algo::Instrument instId, std::size_t ordId);

    public:
        [[nodiscard]]
        static boost::asio::awaitable<BybitStockExchange> create(algo::TradingMode mode, const Credentials& credentials, boost::asio::io_context& ioc);

    private:
        friend class StockExchange;

        BybitConnector m_connector;
    };
}
