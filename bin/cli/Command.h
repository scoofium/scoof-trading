#pragma once

#include <optional>
#include <cstddef>
#include <boost/asio/awaitable.hpp>

#include "connector/BridgeCredentials.h"

class Command {
public:
    explicit Command(BridgeCredentials&& credentials) noexcept:
        m_credentials(std::move(credentials)) {}

    virtual ~Command() = default;

    virtual boost::asio::awaitable<void> exec() = 0;

    static std::optional<std::unique_ptr<Command>> parse(int argc, char** argv);

protected:
    static std::optional<BridgeCredentials> parse_credentials(const std::string& filename);

    BridgeCredentials m_credentials;
};

class DownloadData final : public Command {
public:
    explicit DownloadData(BridgeCredentials&& cfg, const std::chrono::milliseconds timerange) noexcept:
        Command(std::move(cfg)),
        m_timerange(timerange) {}

    boost::asio::awaitable<void> exec() override;

private:
    std::chrono::milliseconds m_timerange;
};