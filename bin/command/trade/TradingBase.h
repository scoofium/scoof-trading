#pragma once

#include <boost/asio/deadline_timer.hpp>
#include <boost/asio/signal_set.hpp>
#include "boost/log/trivial.hpp"

#include "command/Command.h"

class TradingBase: public Command {
public:
    explicit TradingBase(core::Credentials&& credentials) noexcept:
        Command(std::move(credentials)) {}

protected:
    void signal_handler(const boost::system::error_code &error, const int signal_number) {
        if (!error) {
            BOOST_LOG_TRIVIAL(info) << "SIG" << sigabbrev_np(signal_number) << " received";
        } else {
            BOOST_LOG_TRIVIAL(error) << "Error: " << error.message() << std::endl;
        }

        m_running.clear();
    }

    std::atomic_flag m_running = ATOMIC_FLAG_INIT;
};