#pragma once

#include "Strategy.h"
#include "algo/indicators/ADX.h"
#include "algo/indicators/Ma.h"
#include "algo/indicators/MinusDI.h"
#include "algo/indicators/PlusDI.h"
#include "algo/indicators/Rsi.h"
#include "boost/log/trivial.hpp"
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
            GROWING,
            FAILING,
        };

        std::string_view to_string(const TrendState state) const noexcept {
            switch (state) {
                case TrendState::GROWING: return "GROWING";
                case TrendState::FAILING: return "FAILING";
                default: std::unreachable();
            }
        }

        class IndicatorData final {
        public:
            double rsi;
            double adx;
            double plus_di;
            double minus_di;
            double price;
        };

        class BuySellEvent final: public algo::CauseMessage {
        public:
            explicit BuySellEvent(const IndicatorData& indicatorData) noexcept:
                m_data(indicatorData){}

            [[nodiscard]]
            std::string what() const noexcept override {
                return std::format("rsi: {}, adx: {}, plus_di: {}, minus_di: {}, open_price: {}", m_data.rsi, m_data.adx, m_data.plus_di, m_data.minus_di, m_data.price);
            }

            IndicatorData m_data;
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

        boost::asio::awaitable<void> finalize_impl(algo::StockExchange<Exchange> &exchange) {
            const auto placed_orders = co_await exchange.orders_pending();
            for (const auto& order : placed_orders) {
                co_await exchange.cancel_order(algo::Instrument::BTC_USDT, order.ordId);
            }
        }

        boost::asio::awaitable<void> execute_impl(const std::chrono::milliseconds& now, algo::StockExchange<Exchange> &exchange) {
            auto aw = handle_filled_order(exchange);
            constexpr algo::TimeBar bar{1, algo::TimeResolution::SEC};
            const auto candles = co_await exchange.candles(algo::Instrument::BTC_USDT, bar, now, std::chrono::seconds(180));
            co_await std::move(aw);

            const auto indicators = calculate_indicators(candles);
            const auto new_state = transition_state(indicators);
            if (new_state != m_trade_state) {
                m_trade_state = new_state;
                if (m_trade_state == TrendState::GROWING) {
                    m_buy_indicator = indicators;
                }

                auto msg = std::make_unique<BuySellEvent>(indicators);
                co_await react_somehow(exchange, std::move(msg), candles);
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
                    BOOST_LOG_TRIVIAL(info) << algo::to_string(order.order_type) << " Order " << ordId << ": " << algo::to_string(state);
                }
            }
            for (const auto ordId: to_erase) {
                m_pending_orders.erase(ordId);
            }
        }

        boost::asio::awaitable<void> react_somehow(algo::StockExchange<Exchange> &exchange, std::unique_ptr<algo::CauseMessage>&& message, const algo::Candles& candles) {
            constexpr double amount = 0.003;
            algo::OrderType ty;
            std::double_t price_to_trade;
            switch (m_trade_state) {
                case TrendState::GROWING: {
                    ty = algo::OrderType::BUY;
                    price_to_trade = candles.low().back();
                    break;
                }
                case TrendState::FAILING: {
                    ty = algo::OrderType::SELL;
                    price_to_trade = candles.high().back();
                    break;
                }
                default: std::unreachable();
            }

            const auto order = co_await exchange.place_order(std::move(message), algo::Instrument::BTC_USDT, ty, amount, price_to_trade);
            m_pending_orders.emplace(order.ordId, order);
        }

        TrendState transition_state(const IndicatorData& indicators) const noexcept {
            if (enter_trade(indicators)) {
                assertion(exit_trade(indicators) == false, "controversial condition");
                return TrendState::GROWING;
            }
            if (exit_trade(indicators)) {
                assertion(enter_trade(indicators) == false, "controversial condition");
                return TrendState::FAILING;
            }
            return m_trade_state;
        }

        IndicatorData calculate_indicators(const algo::Candles& candles) const {
            constexpr auto opt_period = 179;
            const indicator::Rsi rsi_ind(opt_period);
            const auto rsi = rsi_ind.eval(candles.close());

            const indicator::ADX adx_ind(90);
            const auto adx = adx_ind.eval(candles.high(), candles.low(), candles.close());

            const indicator::PlusDI plusdi_ind(opt_period);
            const auto plus_di = plusdi_ind.eval(candles.high(), candles.low(), candles.close());

            const indicator::MinusDI minusdi_ind(opt_period);
            const auto minus_di = minusdi_ind.eval(candles.high(), candles.low(), candles.close());

            return IndicatorData{rsi, adx, plus_di, minus_di, candles.open().back()};
        }

        static bool enter_trade(const IndicatorData& indicators) {
            return (indicators.rsi < 30.0 && indicators.adx > 30.0);
        }

        bool exit_trade(const IndicatorData& indicators) const {
            return (indicators.rsi > 70.0 && indicators.adx > 30.0) && indicators.price >= m_buy_indicator.price;
        }

        std::unordered_map<std::size_t, algo::Order> m_pending_orders;
        TrendState m_trade_state{TrendState::FAILING};
        IndicatorData m_buy_indicator{};
    };
}