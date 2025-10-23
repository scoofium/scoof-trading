#include "OkxStockExchange.h"

#include "boost/log/trivial.hpp"

namespace core::okx {
    boost::asio::awaitable<algo::Balance> OkxStockExchange::balance_impl(const std::string_view ccy) {
        auto bal = co_await m_connector.balance(ccy);
        if (!bal.has_value()) {
            BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << bal.error().what() << '"';
            throw std::runtime_error("Couldn't get balance");
        }

        co_return bal.value();
    }

    boost::asio::awaitable<algo::OrderState> OkxStockExchange::order_details_impl(const algo::Instrument instId, const std::size_t ordId) {
        auto order_detail = co_await m_connector.order_details(instId, ordId);
        if (!order_detail.has_value()) {
            BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << order_detail.error().what() << '"';
            throw std::runtime_error("Couldn't get balance");
        }

        co_return order_detail.value();
    }

    boost::asio::awaitable<std::vector<algo::Order>> OkxStockExchange::orders_pending_impl() {
        auto orders = co_await m_connector.orders_pending();
        if (!orders.has_value()) {
            BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << orders.error().what() << '"';
            throw std::runtime_error("Couldn't get pending orders");
        }

        co_return orders.value();
    }

    boost::asio::awaitable<algo::Ticker> OkxStockExchange::ticker_impl(const algo::Instrument instId) {
        auto ticker = co_await m_connector.ticker(instId);
        if (!ticker.has_value()) {
            BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << ticker.error().what() << '"';
            throw std::runtime_error("Couldn't get ticker");
        }

        co_return ticker.value();
    }

    boost::asio::awaitable<algo::Candles> OkxStockExchange::candles_impl(const algo::Instrument instId, algo::TimeBar bar, const std::chrono::milliseconds before) {
        auto candles = co_await m_connector.history_candles(instId, bar, before);
        if (!candles.has_value()) {
            BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << candles.error().what() << '"';
            throw std::runtime_error("Couldn't get ticker");
        }

        co_return std::move(candles.value());
    }

    boost::asio::awaitable<algo::Order> OkxStockExchange::place_order_impl(const algo::Instrument instId, const algo::OrderType type, const double amount, const double price) {
        auto order = co_await m_connector.place_order(instId, type, amount, price);
        if (!order.has_value()) {
            BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << order.error().what() << '"';
            throw std::runtime_error("Couldn't place order");
        }

        co_return order.value();
    }

    boost::asio::awaitable<OkxStockExchange> OkxStockExchange::create_production_connection(const BridgeCredentials &credentials) {
        co_return OkxStockExchange(co_await OkxConnector::create_production_connection(credentials));
    }

    boost::asio::awaitable<OkxStockExchange> OkxStockExchange::create_demo_connection(const BridgeCredentials &credentials) {
        co_return OkxStockExchange(co_await OkxConnector::create_demo_connection(credentials));
    }
}