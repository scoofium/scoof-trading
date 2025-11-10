#pragma once

#include <boost/asio/awaitable.hpp>

#include "Currency.h"
#include "candle/Candles.h"
#include "StockMessages.h"
#include "CauseMessage.h"

namespace core::algo {
    /** *
     * CRTP base class for stock exchange API
     */
    template<typename Derived>
    class StockExchange {
    public:
        [[nodiscard]]
        std::optional<std::chrono::milliseconds> tick() {
            return static_cast<Derived*>(this)->tick_impl();
        }

        [[nodiscard]]
        boost::asio::awaitable<Balance> balance(const Currency ccy) {
            return static_cast<Derived*>(this)->balance_impl(ccy);
        }

        [[nodiscard]]
        boost::asio::awaitable<OrderState> order_details(Instrument instId, std::size_t ordId) {
            return static_cast<Derived*>(this)->order_details_impl(instId, ordId);
        }

        [[nodiscard]]
        boost::asio::awaitable<std::vector<Order>> orders_pending() {
            return static_cast<Derived*>(this)->orders_pending_impl();
        }

        [[nodiscard]]
        boost::asio::awaitable<Candles> candles(const Instrument instId, TimeBar bar, const std::chrono::milliseconds now, const std::chrono::seconds diff) {
            return static_cast<Derived*>(this)->candles_impl(instId, bar, now, diff);
        }

        [[nodiscard]]
        boost::asio::awaitable<Order> place_order(std::unique_ptr<CauseMessage>&& message, Instrument instId, OrderType type, double amount, double price) {
            return static_cast<Derived*>(this)->place_order_impl(std::move(message), instId, type, amount, price);
        }

        [[nodiscard]]
        boost::asio::awaitable<std::size_t> cancel_order(Instrument instId, std::size_t ordId) {
            return static_cast<Derived*>(this)->cancel_order_impl(instId, ordId);
        }
    };
}
