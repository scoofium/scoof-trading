#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

namespace scoof::redis {
    struct RedisOptions final {
        // Connects over TLS, checking the server's certificate as the HTTPS client does: against
        // `ca_certificates` if given, else the system CA store, else the built-in bundle.
        bool tls = false;
        // PEM CA certificates to trust instead of the system CA store and the built-in bundle.
        std::string ca_certificates{};

        // Sent with HELLO on each connection, when `password` is not empty; Redis's user is
        // "default" unless ACLs name others.
        std::string username = "default";
        std::string password{};
        // The database SELECTed on each connection.
        int database = 0;
        // Named with CLIENT SETNAME, for CLIENT LIST; empty for none.
        std::string client_name = "scoof";

        // Each of resolving, connecting and the TLS handshake.
        std::chrono::milliseconds connect_timeout = std::chrono::seconds(10);
        // From execute() to the replies, including waiting to be connected: a request still
        // waiting for its replies then fails with errc::timeout.
        std::chrono::milliseconds request_timeout = std::chrono::seconds(10);
        // A connection idle this long is sent a PING, and one that answers nothing for twice
        // as long is taken for dead and replaced.
        std::chrono::milliseconds health_check_interval = std::chrono::seconds(2);
        // How long to wait before connecting again, after a connection fails or is lost.
        // Must not be zero, which would stop the client at the first failure.
        std::chrono::milliseconds reconnect_wait = std::chrono::seconds(1);
        // Replies larger than this break the connection, rather than growing the read buffer
        // without bound.
        std::size_t max_read_size = 64 * 1024 * 1024;

        // Told what the connection does, in lines for people: connecting, failing to,
        // reconnecting. The only way to learn why the server cannot be reached, as requests
        // simply wait for it until they time out. Called on the event loop's thread.
        std::function<void(std::string_view)> log{};
    };
}
