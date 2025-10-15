#pragma once

#include <boost/asio/awaitable.hpp>
#include "connector/BridgeCredentials.h"

class Command {
public:
    explicit Command(core::BridgeCredentials&& credentials) noexcept:
        m_credentials(std::move(credentials)) {}

    virtual ~Command() = default;

    virtual boost::asio::awaitable<void> exec(boost::asio::io_context& ioc) = 0;

protected:
    core::BridgeCredentials m_credentials;
};

class DownloadData final : public Command {
public:
    explicit DownloadData(core::BridgeCredentials&& cfg, const std::chrono::milliseconds timerange) noexcept:
        Command(std::move(cfg)),
        m_timerange(timerange) {}

    boost::asio::awaitable<void> exec(boost::asio::io_context& ioc) override;

private:
    std::chrono::milliseconds m_timerange;
};

class Playground final: public Command {
public:
    explicit Playground(core::BridgeCredentials&& credentials) noexcept:
        Command(std::move(credentials)) {}

    boost::asio::awaitable<void> exec(boost::asio::io_context& ioc) override;
};