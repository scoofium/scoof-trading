#include "BybitStockExchange.h"

#include <utils/Timestamp.h>
#include "boost/log/trivial.hpp"

namespace core::bybit {
    template<typename T>
    static T unwrap_or_report_error(std::expected<T, BybitError> && msg) {
        if (!msg.has_value()) {
            BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << msg.error().what() << '"';
            throw std::runtime_error("Couldn't get value");
        }

        return std::move(msg.value());
    }

    std::chrono::milliseconds BybitStockExchange::tick_impl() {
        return timestamp::timestamp_ms();
    }

    boost::asio::awaitable<algo::Balance> BybitStockExchange::balance_impl(const algo::Currency ccy) {
        auto bal = co_await m_connector.balance(ccy);
        co_return unwrap_or_report_error(std::move(bal));
    }

    boost::asio::awaitable<algo::OrderState> BybitStockExchange::order_details_impl(const algo::Instrument instId, const std::size_t ordId) {
        auto order_detail = co_await m_connector.order_details(instId, ordId);
        co_return unwrap_or_report_error(std::move(order_detail));
    }

    boost::asio::awaitable<std::vector<algo::Order>> BybitStockExchange::orders_pending_impl() {
        auto orders = co_await m_connector.orders_pending();
        co_return unwrap_or_report_error(std::move(orders));
    }

    boost::asio::awaitable<algo::Ticker> BybitStockExchange::ticker_impl(const algo::Instrument instId) {
        co_return unwrap_or_report_error(co_await m_connector.ticker(instId));
    }

    boost::asio::awaitable<algo::Candles> BybitStockExchange::candles_impl(const algo::Instrument instId, algo::TimeBar bar, const std::chrono::milliseconds now, const std::chrono::seconds diff) {
        auto candles = co_await m_connector.history_candles(instId, bar, now, diff);
        co_return unwrap_or_report_error(std::move(candles));
    }

    boost::asio::awaitable<algo::Order> BybitStockExchange::place_order_impl(std::unique_ptr<algo::CauseMessage>&&, const algo::Instrument instId, const algo::OrderType type, const double amount, const double price) {
        co_return unwrap_or_report_error(co_await m_connector.place_order(instId, type, amount, price));
    }

    boost::asio::awaitable<std::size_t> BybitStockExchange::cancel_order_impl(const algo::Instrument instId, const std::size_t ordId) {
        auto order = co_await m_connector.cancel_order(instId, ordId);
        co_return unwrap_or_report_error(std::move(order));
    }

    boost::asio::awaitable<BybitStockExchange> BybitStockExchange::create(const algo::TradingMode mode, const Credentials &credentials, boost::asio::io_context& ioc) {
        co_return BybitStockExchange(co_await BybitConnector::create_connection(mode, credentials, ioc));
    }
}
