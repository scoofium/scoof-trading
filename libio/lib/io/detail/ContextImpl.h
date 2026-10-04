#pragma once

#include <atomic>
#include <cstddef>

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>

namespace scoof::io::detail {
    // What an IOContext holds, for the libraries whose clients run on it. They keep state of
    // their own on the io_context as Asio services (boost::asio::use_service), which live and
    // die with it, as libconnect does its TLS contexts.
    struct ContextImpl final {
        // Only ever run by one thread at a time, which spares the scheduler its cross-thread
        // wake-ups; posting from other threads stays safe.
        boost::asio::io_context io{BOOST_ASIO_CONCURRENCY_HINT_1};
        // Keeps run() going while there is nothing to do, until stop().
        boost::asio::executor_work_guard<boost::asio::io_context::executor_type> work{boost::asio::make_work_guard(io)};

        // Clients made on the context and not yet destroyed, to catch a context destroyed first;
        // see SessionHandle.
        std::atomic<std::size_t> clients{0};
    };
}
