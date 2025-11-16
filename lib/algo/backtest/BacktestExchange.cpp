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
        long count = -1;
        for (std::size_t i = m_tick; count < diff.count(); --i) {
            count+=1;

            if (const auto ts = m_candles.timestamp(i); ts <= now) {
                continue;
            }

            algo::Candles result;
            result.reverse(diff.count());

            for (std::size_t j=i-diff.count(); j < i; ++j) {
                const auto ts0 = m_candles.timestamp(j);
                result.add_candle(ts0, m_candles.open(j), m_candles.high(j), m_candles.low(j), m_candles.close(j), m_candles.volume(j));
            }

            assertion(static_cast<std::size_t>(diff.count()) == result.size(), "Must be");
            co_return result;
        }
        throw std::runtime_error("No candles available before the specified time");
    }

    void BacktestExchange::adjust_new_order(const algo::Order& ord) {
        const auto [tradable, stablecoin] = algo::to_currencies(ord.instrument);
        switch (ord.order_type) {
            case algo::OrderType::BUY: {
                const auto [balance, frozen_balance, available_balance] = m_balance.balance(stablecoin);
                const auto buy_amount = ord.amount*ord.price;
                if (buy_amount > available_balance) {
                    pending_order(ord, algo::OrderState::Canceled);
                    break;
                }

                const algo::Balance updated_stablecoin{
                    balance,
                    frozen_balance+buy_amount,
                    available_balance-buy_amount
                };
                m_balance.update_balance(stablecoin, updated_stablecoin);
                break;
            }
            case algo::OrderType::SELL: {
                const auto [balance, frozen_balance, available_balance] = m_balance.balance(tradable);
                if (ord.amount > available_balance) {
                    pending_order(ord, algo::OrderState::Canceled);
                    break;
                }

                const algo::Balance updated_tradable{
                    balance,
                    frozen_balance+ord.amount,
                    available_balance-ord.amount
                };
                m_balance.update_balance(tradable, updated_tradable);
                break;
            }
            default: std::unreachable();
        }
    }

    boost::asio::awaitable<algo::Order> BacktestExchange::place_order_impl(std::unique_ptr<algo::CauseMessage> &&message, const algo::Instrument instId, const algo::OrderType type, const double amount, const double price) {
        const auto ord_id = m_ord_id_counter++;

        std::cout << "--------" << std::endl;
        std::cout << "Placed " << to_string(type) <<  " order " << ord_id << " for " << amount << " at price " << price << std::endl;
        std::cout << "Message: " << message->what() << std::endl;
        std::cout << "Wallet: " << m_balance.balance(algo::Currency::EUR) << std::endl;
        std::cout << "Wallet: " << m_balance.balance(algo::Currency::BTC) << std::endl;
        std::cout << "--------" << std::endl;

        algo::Order ord{amount, price, ord_id, instId, type};
        pending_order(ord, algo::OrderState::Live);

        adjust_new_order(ord);
        co_return ord;
    }

    boost::asio::awaitable<std::size_t> BacktestExchange::cancel_order_impl(algo::Instrument, const std::size_t ordId) {
        const auto& ord = m_orders.at(ordId);
        cancel_ord(ord);
        co_return ordId;
    }

    void BacktestExchange::cancel_ord(const algo::Order& ord) {
        pending_order(ord, algo::OrderState::Canceled);

        const auto [tradable, stablecoin] = algo::to_currencies(ord.instrument);
        switch (ord.order_type) {
            case algo::OrderType::BUY: {
                const auto [balance, frozen_balance, available_balance] = m_balance.balance(stablecoin);
                const auto buy_amount = ord.amount*ord.price;
                const algo::Balance updated_stablecoin{
                    balance,
                    frozen_balance-buy_amount,
                    available_balance+buy_amount
                };
                m_balance.update_balance(stablecoin, updated_stablecoin);
                break;
            }
            case algo::OrderType::SELL: {
                const auto [balance, frozen_balance, available_balance] = m_balance.balance(tradable);
                const algo::Balance updated_tradable{
                    balance,
                    frozen_balance-ord.amount,
                    available_balance+ord.amount
                };
                m_balance.update_balance(tradable, updated_tradable);
                break;
            }
            default: std::unreachable();
        }
    }

    void BacktestExchange::try_fill_pending_orders() {
        for (const auto& [ord_id, state]: m_order_states) {
            if (state != algo::OrderState::Live) {
                continue;
            }

            const auto& ord = m_orders.at(ord_id);
            const auto [tradable, stablecoin] = algo::to_currencies(ord.instrument);
            const auto bal_tradable = m_balance.balance(tradable);
            const auto bal_stablecoin = m_balance.balance(stablecoin);

            switch (ord.order_type) {
                case algo::OrderType::BUY: {
                    const auto trade_volume = ord.amount*ord.price;
                    if (const auto low = m_candles.low(m_tick+1); ord.price >= low) {
                        pending_order(ord, algo::OrderState::Filled);
                        algo::Balance updated_tradable{
                            bal_tradable.balance+ord.amount,
                            bal_tradable.frozen_balance,
                            bal_tradable.available_balance+ord.amount
                        };
                        m_balance.update_balance(tradable, updated_tradable);

                        algo::Balance updated_stablecoin{
                            bal_stablecoin.balance-trade_volume,
                            bal_stablecoin.frozen_balance-trade_volume,
                            bal_stablecoin.available_balance
                        };
                        m_balance.update_balance(stablecoin, updated_stablecoin);
                        continue;
                    }

                    if (trade_volume > bal_stablecoin.frozen_balance) {
                        cancel_ord(ord);
                        continue;
                    }

                    std::unreachable();
                }
                case algo::OrderType::SELL: {
                    if (const auto high = m_candles.high(m_tick+1); ord.price <= high) {
                        pending_order(ord, algo::OrderState::Filled);
                        algo::Balance updated_tradable{
                            bal_tradable.balance-ord.amount,
                            bal_tradable.frozen_balance-ord.amount,
                            bal_tradable.available_balance
                        };
                        m_balance.update_balance(tradable, updated_tradable);

                        algo::Balance updated_stablecoin{
                            bal_stablecoin.balance+(ord.amount*ord.price),
                            bal_stablecoin.frozen_balance,
                            bal_stablecoin.available_balance+(ord.amount*ord.price)
                        };
                        m_balance.update_balance(stablecoin, updated_stablecoin);
                        continue;
                    }

                    if (ord.amount > bal_tradable.frozen_balance) {
                        cancel_ord(ord);
                        continue;
                    }

                    std::unreachable();
                }
                default: std::unreachable();
            }
        }
    }
}
