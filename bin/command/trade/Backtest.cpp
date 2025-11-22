#include "Backtest.h"

#include <fstream>
#include <iostream>

#include <algo/backtest/BacktestExchange.h>
#include <algo/indicators/TechAnalysis.h>
#include "algo/Wallet.h"
#include "algo/StockMessages.h"
#include <algo/strategy/PrimalStrategy.h>
#include <algo/candle/OhlcvCsvFile.h>

boost::asio::awaitable<void> Backtest::exec(boost::asio::io_context &ioc) {
    core::algo::Wallet wallet{
        {core::algo::Currency::EUR, {1000.0, 0.0, 1000.0}},
        {core::algo::Currency::BTC, {0.0, 0.0, 0.0}},
    };
    const auto init = wallet;

    auto candles = load_candles();
    auto connector = core::backtest::BacktestExchange::create(wallet, std::move(candles), 180);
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
        const auto now = connector.tick();
        if (!now.has_value()) {
            break;
        }

        co_await strategy.execute(now.value());
    }
    co_await strategy.finalize();

    std::cout << "Before:" << std::endl;
    std::cout << init << std::endl;

    std::cout << "After:" << std::endl;
    std::cout << wallet << std::endl;
}

core::algo::Candles Backtest::load_candles() {
    std::ifstream ifs(m_data_filename);
    if (!ifs.is_open()) {
        throw std::runtime_error(std::format("Cannot open data file '{}'", m_data_filename));
    }

    auto candles = core::algo::OhlcvCsvFile::load(ifs);
    if (!candles.has_value()) {
        throw std::runtime_error(std::format("Cannot load candles file '{}'", m_data_filename));
    }

    return std::move(candles.value());
}