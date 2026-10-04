#pragma once

#include <atomic>
#include <cstddef>
#include <expected>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ssl/context.hpp>

#include "tls/TlsSetupError.h"

namespace scoof::io::detail {
    struct ContextImpl final {
        // Shares the TLS context of the clients made with the same `ca_certificates` (empty for
        // the system CA store), making it on the first; failures are not kept, so a later client
        // tries again. May be called from any thread.
        [[nodiscard]]
        std::expected<std::shared_ptr<boost::asio::ssl::context>, tls::TlsSetupError> tls_context(std::string_view ca_certificates);

        // Only ever run by one thread at a time, which spares the scheduler its cross-thread
        // wake-ups; posting from other threads stays safe.
        boost::asio::io_context io{BOOST_ASIO_CONCURRENCY_HINT_1};
        // Keeps run() going while there is nothing to do, until stop().
        boost::asio::executor_work_guard<boost::asio::io_context::executor_type> work{boost::asio::make_work_guard(io)};

        std::mutex tls_mutex;
        std::unordered_map<std::string, std::shared_ptr<boost::asio::ssl::context>> tls_contexts;

        // Clients made on the context and not yet destroyed, to catch a context destroyed first.
        std::atomic<std::size_t> clients{0};
    };
}
