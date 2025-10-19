#pragma once

#include <iostream>
#include "Strategy.h"
#include "algo/indicators/Ma.h"
#include "algo/indicators/Rsi.h"
#include "utils/Timestamp.h"

namespace core::strategy {
    template<typename Exchange>
    class MAStrategy final: public Strategy<MAStrategy<Exchange>, Exchange> {
    public:
        explicit MAStrategy(algo::StockExchange<Exchange>& exchange) noexcept:
            Strategy<MAStrategy, Exchange>{exchange} {}

    protected:
        friend class Strategy<MAStrategy, Exchange>;

        boost::asio::awaitable<void> execute_impl(algo::StockExchange<Exchange> &exchange) {
            const auto now = timestamp::timestamp_ms();
            const auto candles = co_await exchange.candles(algo::Instrument::BTC_EUR, now - std::chrono::minutes(60));

            std::cout << "MA: " << indicator::Ma::eval(candles.close()) << std::endl;
            std::cout << "RSI: " << indicator::Rsi::eval(candles.open()) << std::endl;
        }
    };
}
