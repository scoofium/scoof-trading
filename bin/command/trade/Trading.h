#pragma once

#include "TradingBase.h"
#include "algo/StockMessages.h"

#include "algo/strategy/PrimalStrategy.h"
#include "connector/okx/OkxStockExchange.h"
#include "algo/indicators/TechAnalysis.h"


class Trading final: public TradingBase {
public:
    explicit Trading(const core::algo::TradingMode mode, core::Credentials&& credentials) noexcept:
        TradingBase(std::move(credentials)),
        m_mode(mode) {}

    boost::asio::awaitable<void> exec(boost::asio::io_context &ioc) override {
        auto connector = co_await core::okx::OkxStockExchange::create(m_mode, m_credentials);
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

private:
    core::algo::TradingMode m_mode;
};