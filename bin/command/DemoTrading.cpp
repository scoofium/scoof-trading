#include "DemoTrading.h"

#include <boost/asio/deadline_timer.hpp>

#include "algo/strategy/MAStrategy.h"
#include "connector/okx/OkxStockExchange.h"
#include <boost/asio/signal_set.hpp>

#include "boost/log/trivial.hpp"


boost::asio::awaitable<void> DemoTrading::exec(boost::asio::io_context &ioc) {
    auto connector = co_await core::okx::OkxStockExchange::create_demo_connection(m_credentials);
    core::strategy::MAStrategy strategy(connector);

    boost::asio::signal_set signals(ioc, SIGINT, SIGTERM);
    signals.async_wait(std::bind(&DemoTrading::signal_handler, this, std::placeholders::_1, std::placeholders::_2));

    //boost::asio::deadline_timer t(ioc);

    m_running.test_and_set();
    while (m_running.test()) {
        co_await strategy.execute();
        //t.expires_from_now(boost::posix_time::milliseconds(100));
        //co_await t.async_wait(boost::asio::use_awaitable);
    }
}

void DemoTrading::signal_handler(const boost::system::error_code &error, const int signal_number) {
    BOOST_LOG_TRIVIAL(info) << "SIG" << sigabbrev_np(signal_number) << " received";
    if (!error) {
        m_running.clear();
    }
}