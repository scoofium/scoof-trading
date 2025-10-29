#pragma once
#include "algo/StockExchange.h"
#include "utils/Timestamp.h"

namespace core::backtest {
    class BacktestExchange final: public algo::StockExchange<BacktestExchange> {
    public:
        explicit BacktestExchange(const algo::Balance& bal, algo::Candles&& candles, const std::size_t first_tick) noexcept:
            m_balance(bal),
            m_candles(std::move(candles)),
            m_tick(first_tick) {}

        static BacktestExchange create(const algo::Balance& bal, algo::Candles&& candles, const std::size_t first_tick) {
            return BacktestExchange(bal, std::move(candles), first_tick);
        }

    private:
        friend class StockExchange;

        [[nodiscard]]
        std::chrono::milliseconds tick_impl() {
            try_fill_pending_orders();
            return m_candles.timestamp(m_tick++);
        }

        [[nodiscard]]
        boost::asio::awaitable<algo::Balance> balance_impl(std::string_view) {
            co_return m_balance;
        }

        [[nodiscard]]
        boost::asio::awaitable<algo::OrderState> order_details_impl(algo::Instrument instId, const std::size_t ordId) {
            co_return m_order_states.at(ordId);
        }

        [[nodiscard]]
        boost::asio::awaitable<std::vector<algo::Order>> orders_pending_impl() {
            std::vector<algo::Order> pending_orders;
            for (auto& [ord, state]: m_order_states) {
                if (state == algo::OrderState::Live) {
                    pending_orders.push_back(m_orders.at(ord));
                }
            }

            co_return pending_orders;
        }

        [[nodiscard]]
        boost::asio::awaitable<algo::Candles> candles_impl(const algo::Instrument, algo::TimeBar, const std::chrono::milliseconds now, const std::chrono::seconds diff) {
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

        void try_fill_pending_orders() {
            for (const auto& [ord_id, state]: m_order_states) {
                if (state != algo::OrderState::Live) {
                    continue;
                }

                const auto& ord = m_orders.at(ord_id);
                switch (ord.order_type) {
                    case algo::OrderType::BUY: {
                        const auto low = m_candles.low(m_tick+1);
                        if (ord.price >= low) {
                            pending_order(ord, algo::OrderState::Filled);
                        }
                        break;
                    }
                    case algo::OrderType::SELL: {
                        const auto high = m_candles.high(m_tick+1);
                        if (ord.price <= high) {
                            pending_order(ord, algo::OrderState::Filled);
                        }
                        break;
                    }
                    default: std::unreachable();
                }
            }
        }

        algo::Balance m_balance;
        algo::Candles m_candles;
        std::unordered_map<std::size_t, algo::Order> m_orders;
        std::unordered_map<std::size_t, algo::OrderState> m_order_states;
        std::size_t m_tick{};
        std::size_t m_ord_id_counter{};
    };
}