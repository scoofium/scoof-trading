#pragma once

#include <iostream>
#include "Strategy.h"
#include "algo/indicators/ADX.h"
#include "algo/indicators/Ma.h"
#include "algo/indicators/Rsi.h"
#include "utils/Timestamp.h"

namespace core::strategy {
    template<typename Exchange>
    class MAStrategy final: public Strategy<MAStrategy<Exchange>, Exchange> {
    public:
        explicit MAStrategy(algo::StockExchange<Exchange>& exchange) noexcept:
            Strategy<MAStrategy, Exchange>{exchange} {}

    private:
        friend class Strategy<MAStrategy, Exchange>;

        boost::asio::awaitable<void> setup_impl(algo::StockExchange<Exchange> &exchange) {
            const auto placed_orders = co_await exchange.orders_pending();
            m_pending_orders.reserve(placed_orders.size());
            for (const auto& order : placed_orders) {
                m_pending_orders.emplace(order.ordId, order);
                BOOST_LOG_TRIVIAL(info) << "Placed order " << order.ordId;
            }

            BOOST_LOG_TRIVIAL(info) << "MAStrategy setup complete";
        }

        boost::asio::awaitable<void> execute_impl(algo::StockExchange<Exchange> &exchange) {
            auto aw = handle_filled_order(exchange);

            const auto now = timestamp::timestamp_ms();
            constexpr algo::TimeBar bar{1, algo::TimeResolution::SEC};
            const auto candles = co_await exchange.candles(algo::Instrument::BTC_EUR, bar, now - std::chrono::seconds(100));
            co_await std::move(aw);

            std::cout << "MA: " << indicator::Ma::eval(candles.close()) << std::endl;
            std::cout << "RSI: " << indicator::Rsi::eval(candles.close()) << std::endl;
            std::cout << "ADX: " << indicator::ADX::eval(candles.high(), candles.low(), candles.close()) << std::endl;
        }

        boost::asio::awaitable<void> handle_filled_order(algo::StockExchange<Exchange> &exchange) {
            for (const auto& [ordId, order]: m_pending_orders) {
                const auto state = co_await exchange.order_details(order.instrument, ordId);
                if (state == algo::OrderState::Live) {
                    continue;
                }
                m_pending_orders.erase(ordId);

                if (state != algo::OrderState::Filled) {
                    BOOST_LOG_TRIVIAL(info) << "Order " << ordId << ": " << algo::to_string(state);
                }
            }
        }

        std::unordered_map<std::size_t, algo::Order> m_pending_orders;
    };
}
