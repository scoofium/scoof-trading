#include "BacktestExchange.h"

#include <iostream>

namespace core::backtest {
    boost::asio::awaitable<std::vector<algo::Order>> BacktestExchange::orders_pending_impl() {
        std::vector<algo::Order> pending_orders;
        for (auto& [ord, state]: m_order_states) {
            if (state == algo::OrderState::Live) {
                pending_orders.push_back(m_orders.at(ord));
            }
        }

        co_return pending_orders;
    }

    boost::asio::awaitable<algo::Candles> BacktestExchange::candles_impl(const algo::Instrument, algo::TimeBar, const std::chrono::milliseconds now, const std::chrono::seconds diff) const {
        for (std::size_t i = m_tick; i < m_candles.size(); ++i) {
            const auto ts = m_candles.timestamp(i);
            if (ts <= now) {
                continue;
            }

            algo::Candles result;
            result.reverse(diff.count());

            for (std::size_t j = i; j < i+diff.count(); ++j) {
                result.add_candle(ts, m_candles.open(j), m_candles.high(j), m_candles.low(j), m_candles.close(j), m_candles.volume(j));
            }
            co_return result;
        }
        throw std::runtime_error("No candles available before the specified time");
    }

    boost::asio::awaitable<algo::Order> BacktestExchange::place_order_impl(std::unique_ptr<algo::CauseMessage> &&message, const algo::Instrument instId, const algo::OrderType type, const double amount, const double price) {
        const auto ord_id = m_ord_id_counter++;

        std::cout << "Placed " << to_string(type) <<  " order " << ord_id << " for " << amount << " at price " << price << std::endl;
        std::cout << "Message: " << message->what() << std::endl;

        algo::Order ord{amount, price, ord_id, instId, type};
        pending_order(ord, algo::OrderState::Live);
        co_return ord;
    }

    void BacktestExchange::try_fill_pending_orders() {
        for (const auto& [ord_id, state]: m_order_states) {
            if (state != algo::OrderState::Live) {
                continue;
            }

            const auto& ord = m_orders.at(ord_id);
            const auto [first, second] = algo::to_currencies(ord.instrument);
            switch (ord.order_type) {
                case algo::OrderType::BUY: {
                    if (const auto low = m_candles.low(m_tick+1); ord.price >= low) {
                        pending_order(ord, algo::OrderState::Filled);
                        continue;
                    }

                    const auto price = ord.price * ord.amount;
                    const auto bal_stablecoin = m_balance.balance(second);
                    if (price > bal_stablecoin.available_balance) {
                        pending_order(ord, algo::OrderState::Canceled);
                    }
                    continue;
                }
                case algo::OrderType::SELL: {
                    const auto bal_tradable = m_balance.balance(first);
                    if (const auto high = m_candles.high(m_tick+1); ord.price <= high) {
                        pending_order(ord, algo::OrderState::Filled);
                        continue;
                    }

                    if (ord.amount > bal_tradable.available_balance) {
                        pending_order(ord, algo::OrderState::Canceled);
                    }
                    continue;
                }
                default: std::unreachable();
            }
        }
    }
}
