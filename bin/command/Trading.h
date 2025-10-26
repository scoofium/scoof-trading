#pragma once

#include "Command.h"
#include "algo/StockMessages.h"

class Trading final: public Command {
public:
    explicit Trading(const core::algo::TradingMode mode, core::BridgeCredentials&& credentials) noexcept:
        Command(std::move(credentials)),
        m_mode(mode) {}

    boost::asio::awaitable<void> exec(boost::asio::io_context& ioc) override;

private:
    void signal_handler(const boost::system::error_code& error, int signal_number);

    std::atomic_flag m_running = ATOMIC_FLAG_INIT;
    core::algo::TradingMode m_mode;
};
