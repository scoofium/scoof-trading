#pragma once

#include "Command.h"

class DemoTrading final: public Command {
public:
    explicit DemoTrading(core::BridgeCredentials&& credentials) noexcept:
        Command(std::move(credentials)) {}

    boost::asio::awaitable<void> exec(boost::asio::io_context& ioc) override;

private:
    void signal_handler(const boost::system::error_code& error, int signal_number);

    std::atomic_flag m_running = ATOMIC_FLAG_INIT;
};
