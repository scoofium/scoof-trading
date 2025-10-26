#pragma once
#include "Command.h"

class DownloadData final : public Command {
public:
    explicit DownloadData(core::Credentials&& cfg, const std::chrono::milliseconds timerange) noexcept:
        Command(std::move(cfg)),
        m_timerange(timerange) {}

    boost::asio::awaitable<void> exec(boost::asio::io_context& ioc) override;

private:
    std::chrono::milliseconds m_timerange;
};
