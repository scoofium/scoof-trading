#pragma once

#include <iostream>
#include "Strategy.h"
#include "algo/indicators/ADX.h"
#include "algo/indicators/Ma.h"
#include "algo/indicators/MinusDI.h"
#include "algo/indicators/PlusDI.h"
#include "algo/indicators/Rsi.h"
#include "utils/Timestamp.h"

namespace core::strategy {
    template<typename Exchange>
    class PrimalStrategy final: public Strategy<PrimalStrategy<Exchange>, Exchange> {
    public:
        explicit PrimalStrategy(algo::StockExchange<Exchange>& exchange) noexcept:
            Strategy<PrimalStrategy, Exchange>{exchange} {}

    private:
        friend class Strategy<PrimalStrategy, Exchange>;

        enum class TrendState {
            NONE,
            GROWING,
            FAILING,
        };

        std::string_view to_string(const TrendState state) const noexcept {
            switch (state) {
                case TrendState::NONE:    return "NONE";
                case TrendState::GROWING: return "GROWING";
                case TrendState::FAILING: return "FAILING";
                default: std::unreachable();
            }
        }

        class IndicatorData final {
        public:
            double ma;
            double rsi;
            double adx;
            double plus_di;
            double minus_di;
        };

        boost::asio::awaitable<void> setup_impl(algo::StockExchange<Exchange> &exchange) {
            const auto placed_orders = co_await exchange.orders_pending();
            m_pending_orders.reserve(placed_orders.size());
            for (const auto& order : placed_orders) {
                m_pending_orders.emplace(order.ordId, order);
                BOOST_LOG_TRIVIAL(info) << "Placed order " << order.ordId;
            }

            BOOST_LOG_TRIVIAL(info) << "PrimalStrategy setup complete";
        }

        boost::asio::awaitable<void> execute_impl(algo::StockExchange<Exchange> &exchange) {
            auto aw = handle_filled_order(exchange);

            const auto now = timestamp::timestamp_ms();
            constexpr algo::TimeBar bar{1, algo::TimeResolution::SEC};
            const auto candles = co_await exchange.candles(algo::Instrument::BTC_EUR, bar, now - std::chrono::seconds(100));
            co_await std::move(aw);

            const auto indicators = calculate_indicators(candles);
            std::cout << "MA: " << indicators.ma << std::endl;
            std::cout << "RSI: " << indicators.rsi << std::endl;
            std::cout << "ADX: " << indicators.adx << std::endl;
            std::cout << "PlusDI: " << indicators.plus_di << std::endl;
            std::cout << "MinusDI: " << indicators.minus_di << std::endl;

           const auto new_state = transition_state(indicators);
            if (new_state != m_trade_state) {
                BOOST_LOG_TRIVIAL(info) << "Transition from " << to_string(m_trade_state) << " to " << to_string(new_state);
                m_trade_state = new_state;

                co_await react_somehow(exchange, candles);
            }
        }

        boost::asio::awaitable<void> handle_filled_order(algo::StockExchange<Exchange> &exchange) {
            std::vector<std::size_t> to_erase;
            for (const auto& [ordId, order]: m_pending_orders) {
                const auto state = co_await exchange.order_details(order.instrument, ordId);
                if (state == algo::OrderState::Live) {
                    continue;
                }
                to_erase.push_back(ordId);

                if (state != algo::OrderState::Filled) {
                    BOOST_LOG_TRIVIAL(info) << "Order " << ordId << ": " << algo::to_string(state);
                }
            }
            for (const auto ordId: to_erase) {
                m_pending_orders.erase(ordId);
            }
        }

        boost::asio::awaitable<void> react_somehow(algo::StockExchange<Exchange> &exchange, const algo::Candles& candles) {
            constexpr double amount = 0.0005;
            switch (m_trade_state) {
                case TrendState::NONE: break;
                case TrendState::GROWING: {
                    const double price = candles.close().back();
                    const auto order = co_await exchange.place_order(algo::Instrument::BTC_EUR, algo::OrderType::BUY, amount, price);
                    m_pending_orders.emplace(order.ordId, order);
                    BOOST_LOG_TRIVIAL(info) << "Placed BUY order " << order.ordId << " for " << amount << " at price " << price;
                    break;
                }
                case TrendState::FAILING: {
                    const double price = candles.close().back();
                    const auto order = co_await exchange.place_order(algo::Instrument::BTC_EUR, algo::OrderType::SELL, amount, price);
                    m_pending_orders.emplace(order.ordId, order);
                    BOOST_LOG_TRIVIAL(info) << "Placed SELL order " << order.ordId << " for " << amount << " at price " << price;
                    break;
                }
                default: std::unreachable();
            }
        }

        TrendState transition_state(const IndicatorData& indicators) const noexcept {
            if (enter_trade(indicators)) {
                return TrendState::GROWING;
            }
            if (exit_trade(indicators)) {
                return TrendState::FAILING;
            }
            return TrendState::NONE;
        }

        IndicatorData calculate_indicators(const algo::Candles& candles) const {
            const auto ma = indicator::Ma::eval(candles.close());
            const auto rsi = indicator::Rsi::eval(candles.close());
            const auto adx = indicator::ADX::eval(candles.high(), candles.low(), candles.close());
            const auto plus_di = indicator::PlusDI::eval(candles.high(), candles.low(), candles.close());
            const auto minus_di = indicator::MinusDI::eval(candles.high(), candles.low(), candles.close());
            return IndicatorData{ma, rsi, adx, plus_di, minus_di};
        }

        static bool enter_trade(const IndicatorData& indicators) {
            return indicators.rsi < 30.0 && indicators.plus_di > indicators.minus_di && indicators.adx > 25.0;
        }

        static bool exit_trade(const IndicatorData& indicators) {
            return indicators.rsi > 70.0 || indicators.minus_di > indicators.plus_di;
        }

        std::unordered_map<std::size_t, algo::Order> m_pending_orders;
        TrendState m_trade_state{TrendState::NONE};
    };
}