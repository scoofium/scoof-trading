#pragma once

#include <boost/asio/awaitable.hpp>
#include "connector/Credentials.h"

class Command {
public:
    explicit Command(core::Credentials&& credentials) noexcept:
        m_credentials(std::move(credentials)) {}

    virtual ~Command() = default;

    virtual boost::asio::awaitable<void> exec(boost::asio::io_context& ioc) = 0;

protected:
    core::Credentials m_credentials;
};