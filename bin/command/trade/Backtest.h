#pragma once

#include "TradingBase.h"
#include <algo/strategy/PrimalStrategy.h>
#include <algo/candle/OhlcvCsvFile.h>

class Backtest final: public TradingBase {
public:
    explicit Backtest(core::Credentials&& credentials, std::string&& filename) noexcept:
        TradingBase(std::move(credentials)),
        m_data_filename(std::move(filename)) {}

    boost::asio::awaitable<void> exec(boost::asio::io_context &ioc) override;

private:
    core::algo::Candles load_candles();

    std::string m_data_filename;
};