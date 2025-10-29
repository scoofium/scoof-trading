#pragma once

#include "TradingBase.h"
#include "algo/StockMessages.h"

#include <algo/backtest/BacktestExchange.h>
#include <algo/indicators/TechAnalysis.h>
#include <algo/strategy/PrimalStrategy.h>
#include <algo/candle/OhlcvCsvFile.h>
#include "connector/Credentials.h"

class Backtest final: public TradingBase {
public:
    explicit Backtest(core::Credentials&& credentials, std::string&& filename) noexcept:
        TradingBase(std::move(credentials)),
        m_data_filename(std::move(filename)) {}

    boost::asio::awaitable<void> exec(boost::asio::io_context &ioc) override {
        constexpr core::algo::Balance bal(1000.0, 0.0, 1000.0);
        auto candles = load_candles();
        auto connector = core::backtest::BacktestExchange::create(bal, std::move(candles), 20);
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
            co_await strategy.execute(now);
        }
    }

private:
    core::algo::Candles load_candles() {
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

    std::string m_data_filename;
};