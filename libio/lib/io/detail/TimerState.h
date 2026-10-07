#pragma once

#include <functional>
#include <utility>

#include <boost/asio/io_context.hpp>
#include <boost/asio/steady_timer.hpp>

namespace scoof::io::detail {
    // What a Timer and the wait it started share; the wait's handler keeps it alive.
    struct TimerState final {
        explicit TimerState(boost::asio::io_context& io, std::move_only_function<void()> callback):
            timer(io),
            callback(std::move(callback)) {}

        boost::asio::steady_timer timer;
        std::move_only_function<void()> callback; // empty once run or cancelled
    };
}
