#include "DownloadData.h"

#include <filesystem>
#include <fstream>
#include <iostream>

#include "boost/log/trivial.hpp"
#include <boost/asio/deadline_timer.hpp>

#include "algo/candle/OhlcvCsvFile.h"
#include "connector/bybit/BybitConnector.h"
#include "utils/Timestamp.h"

boost::asio::awaitable<void> DownloadData::exec(boost::asio::io_context& ioc) {
    auto connector = co_await core::bybit::BybitConnector::create_connection(core::algo::TradingMode::DEMO, m_credentials, ioc);
    const auto now = core::timestamp::timestamp_ms();
    auto history_aw = connector.history_candles(core::algo::Instrument::BTC_USDT, core::algo::TimeBar(1, core::algo::TimeResolution::MIN), now, m_timerange);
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

    core::algo::OhlcvCsvFile::save(history.value(), fstream);
    std::cout << "Data saved to " << file_name << std::endl;
}