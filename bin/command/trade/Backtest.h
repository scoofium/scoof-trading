#pragma once

#include "Command.h"
#include "TradingBase.h"
#include "algo/StockMessages.h"

#include "algo/backtest/BacktestExchange.h"
#include "algo/indicators/TechAnalysis.h"
#include "algo/strategy/PrimalStrategy.h"


class Backtest final: public TradingBase {
public:
    explicit Backtest(core::Credentials&& credentials) noexcept:
        TradingBase(std::move(credentials)) {}

    boost::asio::awaitable<void> exec(boost::asio::io_context &ioc) override {
        constexpr core::algo::Balance bal(1000.0, 0.0, 1000.0);
        core::algo::Candles candles;
        auto connector = core::backtest::BacktestExchange::create_connection(bal, std::move(candles));
        core::strategy::PrimalStrategy strategy(connector);

        boost::asio::signal_set signals(ioc, SIGINT, SIGTERM);

        const auto handler = [&](const boost::system::error_code &error, const int signal_number) {
            signal_handler(error, signal_number);
        };
        signals.async_wait(handler);

        core::indicator::TechAnalysis _t;

        co_await strategy.setup();
        m_running.test_and_set();
        while (m_running.test()) {
            const auto now = core::timestamp::timestamp_ms();
            co_await strategy.execute(now);
        }
    }
};