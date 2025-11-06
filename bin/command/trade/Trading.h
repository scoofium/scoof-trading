#pragma once

#include "TradingBase.h"
#include "algo/StockMessages.h"

class Trading final: public TradingBase {
public:
    explicit Trading(const core::algo::TradingMode mode, core::Credentials&& credentials) noexcept:
        TradingBase(std::move(credentials)),
        m_mode(mode) {}

    boost::asio::awaitable<void> exec(boost::asio::io_context &ioc) override;

private:
    core::algo::TradingMode m_mode;
};