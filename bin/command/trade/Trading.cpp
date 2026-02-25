#include "Trading.h"

#include "algo/strategy/PrimalStrategy.h"
#include "connector/bybit/BybitStockExchange.h"
#include "algo/indicators/TechAnalysis.h"

boost::asio::awaitable<void> Trading::exec(boost::asio::io_context &ioc) {
    auto connector = co_await core::bybit::BybitStockExchange::create(m_mode, m_credentials, ioc);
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
        const auto now = connector.tick();
        if (!now.has_value()) {
            break;
        }

        co_await strategy.execute(now.value());
        t.expires_from_now(boost::posix_time::seconds(1));
        co_await t.async_wait(boost::asio::deferred);
    }
}
