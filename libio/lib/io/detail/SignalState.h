#pragma once

#include <functional>
#include <memory>
#include <utility>

#include <boost/asio/io_context.hpp>
#include <boost/asio/signal_set.hpp>

namespace scoof::io::detail {
    // What a SignalWatch and the waits it started share; each wait's handler keeps it alive.
    struct SignalState final: std::enable_shared_from_this<SignalState> {
        SignalState(boost::asio::io_context& io, std::move_only_function<void(int)> callback):
            signals(io),
            callback(std::move(callback)) {}

        // Waits for the next signal, and calls back with it, as long as the watch is active.
        void wait();

        boost::asio::signal_set signals;
        std::move_only_function<void(int)> callback;
        bool active = true;
    };
}
