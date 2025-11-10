#pragma once

#include <boost/asio/awaitable.hpp>

#include "algo/StockExchange.h"

namespace core::strategy {
    template<typename Derived, typename Exchange>
    class Strategy {
    public:
        explicit Strategy(algo::StockExchange<Exchange>& exchange) noexcept:
            m_exchange(exchange) {}

        boost::asio::awaitable<void> setup() {
            return static_cast<Derived*>(this)->setup_impl(m_exchange);
        }

        boost::asio::awaitable<void> finalize() {
            return static_cast<Derived*>(this)->finalize_impl(m_exchange);
        }

        boost::asio::awaitable<void> execute(const std::chrono::milliseconds& now) {
            return static_cast<Derived*>(this)->execute_impl(now, m_exchange);
        }

    protected:
        algo::StockExchange<Exchange>& m_exchange;
    };
}