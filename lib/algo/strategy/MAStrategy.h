#pragma once

#include <iostream>

#include "Strategy.h"

namespace core::strategy {
    template<typename Exchange>
    class MAStrategy final: public Strategy<MAStrategy<Exchange>, Exchange> {
    public:
        explicit MAStrategy(algo::StockExchange<Exchange>& exchange) noexcept:
            Strategy<MAStrategy, Exchange>{exchange} {}

    protected:
        friend class Strategy<MAStrategy, Exchange>;

        boost::asio::awaitable<void> execute_impl(algo::StockExchange<Exchange> &exchange) {
            const auto bal = co_await exchange.ticker(algo::Instrument::BTC_EUR);
            std::cout << bal << std::endl;
        }
    };
}