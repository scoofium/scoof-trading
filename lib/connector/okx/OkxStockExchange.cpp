#include "OkxStockExchange.h"

#include "boost/log/trivial.hpp"

namespace core::okx {
    boost::asio::awaitable<algo::Balance> OkxStockExchange::balance_impl(std::string_view ccy) {
        auto bal = co_await m_connector.balance(ccy);
        if (!bal.has_value()) {
            BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << bal.error().what() << '"';
            throw std::runtime_error("Couldn't get balance");
        }

        co_return bal.value();
    }

    boost::asio::awaitable<OkxStockExchange> OkxStockExchange::create_production_connection(const BridgeCredentials &credentials) {
        co_return OkxStockExchange(co_await OkxConnector::create_production_connection(credentials));
    }

    boost::asio::awaitable<OkxStockExchange> OkxStockExchange::create_demo_connection(const BridgeCredentials &credentials) {
        co_return OkxStockExchange(co_await OkxConnector::create_demo_connection(credentials));
    }
}