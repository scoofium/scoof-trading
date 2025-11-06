#pragma once

#include "algo/StockExchange.h"
#include "algo/Wallet.h"

namespace core::backtest {
    class BacktestExchange final: public algo::StockExchange<BacktestExchange> {
    public:
        explicit BacktestExchange(algo::Wallet& bal, algo::Candles&& candles, const std::size_t first_tick) noexcept:
            m_balance(bal),
            m_candles(std::move(candles)),
            m_tick(first_tick) {}

        static BacktestExchange create(algo::Wallet& bal, algo::Candles&& candles, const std::size_t first_tick) {
            return BacktestExchange(bal, std::move(candles), first_tick);
        }

    private:
        friend class StockExchange;

        [[nodiscard]]
        std::optional<std::chrono::milliseconds> tick_impl() {
            try_fill_pending_orders();
            if (m_candles.size() <= m_tick+1) {
                return std::nullopt;
            }

            return m_candles.timestamp(m_tick++);
        }

        [[nodiscard]]
        boost::asio::awaitable<algo::Balance> balance_impl(const algo::Currency inst) {
            co_return m_balance.balance(inst);
        }

        [[nodiscard]]
        boost::asio::awaitable<algo::OrderState> order_details_impl(algo::Instrument instId, const std::size_t ordId) {
            co_return m_order_states.at(ordId);
        }

        [[nodiscard]]
        boost::asio::awaitable<std::vector<algo::Order>> orders_pending_impl();

        [[nodiscard]]
        boost::asio::awaitable<algo::Candles> candles_impl(algo::Instrument, algo::TimeBar, std::chrono::milliseconds now, std::chrono::seconds diff) const;

        void pending_order(const algo::Order& order, const algo::OrderState state) {
            m_order_states[order.ordId] = state;
            m_orders.emplace(order.ordId, order);
        }

        [[nodiscard]]
        boost::asio::awaitable<algo::Order> place_order_impl(const algo::Instrument instId, const algo::OrderType type, const double amount, const double price) {
            const auto ord_id = m_ord_id_counter++;
            algo::Order ord{amount, price, ord_id, instId, type};
            pending_order(ord, algo::OrderState::Live);
            co_return ord;
        }

        void try_fill_pending_orders();

        algo::Wallet& m_balance;
        algo::Candles m_candles;
        std::unordered_map<std::size_t, algo::Order> m_orders;
        std::unordered_map<std::size_t, algo::OrderState> m_order_states;
        std::size_t m_tick{};
        std::size_t m_ord_id_counter{};
    };
}