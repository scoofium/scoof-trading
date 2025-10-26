#include "Trading.h"

#include <boost/asio/deadline_timer.hpp>
#include <boost/asio/signal_set.hpp>
#include "boost/log/trivial.hpp"

#include "algo/strategy/PrimalStrategy.h"
#include "connector/okx/OkxStockExchange.h"
#include "algo/indicators/TechAnalysis.h"


boost::asio::awaitable<void> Trading::exec(boost::asio::io_context &ioc) {
    auto connector = co_await core::okx::OkxStockExchange::create_connection(m_mode, m_credentials);
    core::strategy::PrimalStrategy strategy(connector);

    boost::asio::signal_set signals(ioc, SIGINT, SIGTERM);

    const auto handler = [&](const boost::system::error_code &error, const int signal_number) {
        signal_handler(error, signal_number);
    };
    signals.async_wait(handler);

    boost::asio::deadline_timer t(ioc);
    core::indicator::TechAnalysis _t;

    co_await strategy.setup();
    m_running.test_and_set();
    while (m_running.test()) {
        const auto now = core::timestamp::timestamp_ms();
        co_await strategy.execute(now);
        t.expires_from_now(boost::posix_time::seconds(1));
        co_await t.async_wait(boost::asio::deferred);
    }
}

void Trading::signal_handler(const boost::system::error_code &error, const int signal_number) {
    if (!error) {
        BOOST_LOG_TRIVIAL(info) << "SIG" << sigabbrev_np(signal_number) << " received";
    } else {
        BOOST_LOG_TRIVIAL(error) << "Error: " << error.message() << std::endl;
    }

    m_running.clear();
}