#include "Command.h"

#include <filesystem>
#include <fstream>
#include <iostream>

#include "boost/log/trivial.hpp"
#include <boost/asio/deadline_timer.hpp>

#include "connector/okx/OkxConnector.h"
#include "utils/Timestamp.h"

boost::asio::awaitable<void> DownloadData::exec(boost::asio::io_context& ioc) {
    auto connector = co_await core::okx::OkxConnector::create_connection(core::algo::TradingMode::DEMO, m_credentials);
    auto history_aw = connector.history_candles(core::algo::Instrument::BTC_EUR, core::algo::TimeBar(1, core::algo::TimeResolution::SEC), m_timerange);
    if (!std::filesystem::exists(".data")) {
        std::filesystem::create_directory(".data");
        std::filesystem::create_directory(".data/history");
    }

    const auto file_name = std::format(".data/history/history_{}.csv", core::timestamp::get_current_time_iso());
    std::ofstream fstream(file_name);
    if (!fstream.is_open()) {
        throw std::runtime_error("Failed to open file " + file_name);
    }

    const auto history = co_await std::move(history_aw);
    if (!history.has_value()) {
        BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << history.error().what() << '"';
        std::cerr << "Couldn't download data" << std::endl;
        co_return;
    }

    history->to_csv(fstream);
    std::cout << "Data saved to " << file_name << std::endl;
}

template<typename T>
[[nodiscard]]
static bool handle_error(const std::expected<T, core::okx::OkxError>& opt, std::string_view message) {
    if (opt.has_value()) {
        return false;
    }

    BOOST_LOG_TRIVIAL(error) << "Server sent error: \"" << opt.error().what() << '"';
    std::cerr << message << std::endl;
    return true;
}

boost::asio::awaitable<void> Playground::exec(boost::asio::io_context& ioc) {
    auto connector = co_await core::okx::OkxConnector::create_connection(core::algo::TradingMode::DEMO, m_credentials);
    const auto balance = co_await connector.balance("BTC");
    if (handle_error(balance, "Couldn't get balance")) co_return;

    std::cout << balance.value() << std::endl;

   // const auto instruments = co_await connector.instruments("SPOT");
    //std::cout << instruments << std::endl;

    //const auto currencies = co_await connector.currencies("SPOT");

    //std::cout << balance.value() << std::endl;

    //const auto order = co_await connector.place_order(core::algo::Instrument::ETH_EUR, core::okx::OkxOrderType::BUY, 0.0001, 3700);
   // if (handle_error(order, "Couldn't place order")) co_return;
    //std::cout << order.value() << std::endl;

    const auto order_history = co_await connector.orders_history("SPOT");
    std::cout << order_history << std::endl;

    const auto order_pending = co_await connector.orders_pending();
    if (handle_error(order_pending, "Couldn't get order pending")) co_return;

    for (auto& ord: order_pending.value()) {
        std::cout << ord << std::endl;

        const auto order_details = co_await connector.order_details(ord.instrument, ord.ordId);
        if (handle_error(order_details, "Couldn't get order details")) co_return;
        std::cout << order_details.value() << std::endl;
    }

    boost::asio::deadline_timer t(ioc);

    for (auto i = 0; i < 10; i++) {
        const auto tick = co_await connector.candles(core::algo::Instrument::BTC_EUR);
        std::cout << tick << std::endl;

        t.expires_from_now(boost::posix_time::milliseconds(1000));
        co_await t.async_wait(boost::asio::use_awaitable);
    }
}
