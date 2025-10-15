#pragma once
#include <string_view>
#include <boost/asio/awaitable.hpp>

#include "StockMessages.h"

namespace core::algo {
    /** *
     * CRTP base class for stock exchange API
     */
    template<typename Derived>
    class StockExchange {
    public:
        [[nodiscard]]
        boost::asio::awaitable<Balance> balance(std::string_view ccy) {
            co_return static_cast<Derived*>(this)->balance_impl(ccy);
        }

        [[nodiscard]]
        boost::asio::awaitable<OrderState> order_details(Instrument instId, std::size_t ordId) {
            co_return static_cast<Derived*>(this)->order_details_impl(instId, ordId);
        }
    };
}