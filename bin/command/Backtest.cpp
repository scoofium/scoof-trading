#include "Backtest.h"

#include <boost/asio/signal_set.hpp>
#include "boost/log/trivial.hpp"

#include "algo/backtest/BacktestExchange.h"
#include "algo/indicators/TechAnalysis.h"
#include "algo/strategy/PrimalStrategy.h"


boost::asio::awaitable<void> Backtest::exec(boost::asio::io_context &ioc) {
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

void Backtest::signal_handler(const boost::system::error_code &error, const int signal_number) {
    if (!error) {
        BOOST_LOG_TRIVIAL(info) << "SIG" << sigabbrev_np(signal_number) << " received";
    } else {
        BOOST_LOG_TRIVIAL(error) << "Error: " << error.message() << std::endl;
    }

    m_running.clear();
}