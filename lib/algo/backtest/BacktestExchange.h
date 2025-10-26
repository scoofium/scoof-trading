#pragma once
#include "algo/StockExchange.h"
#include "utils/Timestamp.h"

namespace core::backtest {
    class BacktestExchange final: public algo::StockExchange<BacktestExchange> {
    public:
        explicit BacktestExchange(const algo::Balance& bal) noexcept:
            m_balance(bal) {}

        static boost::asio::awaitable<BacktestExchange> create_connection(const algo::Balance& bal) {
            co_return BacktestExchange(bal);
        }

    private:
        friend class StockExchange;

        [[nodiscard]]
        boost::asio::awaitable<algo::Balance> balance_impl(std::string_view) {
            co_return m_balance;
        }

        [[nodiscard]]
        boost::asio::awaitable<algo::OrderState> order_details_impl(algo::Instrument instId, std::size_t ordId) {
            co_return m_order_states.at(ordId);
        }

        [[nodiscard]]
        boost::asio::awaitable<std::vector<algo::Order>> orders_pending_impl() {
            co_return std::vector<algo::Order>();
        }

        [[nodiscard]]
        boost::asio::awaitable<algo::Candles> candles_impl(const algo::Instrument instId, algo::TimeBar bar, const std::chrono::milliseconds now, const std::chrono::milliseconds diff) {
            for (std::size_t i = 0; i < m_full_candles.size(); ++i) {
                const auto ts = m_full_candles.timestamp(i);
                if (ts + bar.time() > now-diff) {
                    algo::Candles result;
                    for (std::size_t j = i; j < m_full_candles.size(); ++j) {
                        result.add_candle(
                            m_full_candles.timestamp(j),
                            m_full_candles.open()[j],
                            m_full_candles.high()[j],
                            m_full_candles.low()[j],
                            m_full_candles.close()[j],
                            0.0
                        );
                    }
                    co_return result;
                }
            }
            throw std::runtime_error("No candles available before the specified time");
        }

        [[nodiscard]]
        boost::asio::awaitable<algo::Order> place_order_impl(algo::Instrument instId, algo::OrderType type, double amount, double price) {
            throw std::runtime_error("Not implemented");
        }

        algo::Balance m_balance;
        algo::Candles m_full_candles;
        std::unordered_map<std::size_t, algo::Order> m_orders;
        std::unordered_map<std::size_t, algo::OrderState> m_order_states;
    };
}
