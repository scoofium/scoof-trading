#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>

#include "connect/ilp/IlpVersion.h"
#include "connect/ilp/error/IlpFailure.h"

namespace scoof::ilp {
    struct IlpOptions final {
        // The protocol version of the buffers sent, which the server must take: the client asks
        // it which it does (its /settings) before the first batch, and loses every batch if it
        // does not.
        IlpVersion version = IlpVersion::v3;

        // Where the server takes lines, their designated timestamps in nanoseconds, as IlpBuffer
        // writes them; and where it says which versions it takes, empty if it says nothing, when
        // `version` is taken as given. The defaults are QuestDB's; another database's are its
        // backend's to set (libtsdb's TsdbBackend::ilp_options()).
        std::string write_target = "/write?precision=n";
        std::string settings_target = "/settings";

        // Over TLS, checking the server's certificate as the HTTPS client does; off, plain HTTP,
        // as QuestDB serves by default.
        bool tls = false;
        // PEM CA certificates to trust instead of the system CA store and the built-in bundle.
        std::string ca_certificates{};

        // HTTP Basic credentials, sent when `username` is not empty; or a token, sent as a
        // Bearer one when not empty, instead of them.
        std::string username{};
        std::string password{};
        std::string token{};

        // Connecting, and the TLS handshake if any, together.
        std::chrono::milliseconds connect_timeout = std::chrono::seconds(10);
        // Writing one request and reading its answer: a batch is at most `max_request_bytes`,
        // which this must leave time for.
        std::chrono::milliseconds request_timeout = std::chrono::seconds(10);

        // How long a batch is sent again for, from when it was first sent, after a failure that
        // may not happen again: the server not reached, or failing as it does when busy. Zero
        // sends it once. A batch sent again may be taken twice, if the server took it and its
        // answer was lost: a table that must not hold the same line twice is made with QuestDB's
        // DEDUP UPSERT KEYS.
        std::chrono::milliseconds retry_timeout = std::chrono::seconds(10);
        // The waits between tries, from the first, doubling up to the longest.
        std::chrono::milliseconds first_backoff = std::chrono::milliseconds(10);
        std::chrono::milliseconds max_backoff = std::chrono::seconds(1);

        // Buffers waiting are sent together, up to this many bytes a request; a buffer larger
        // goes alone.
        std::size_t max_request_bytes = 1024 * 1024;
        // send() drops a buffer while this many bytes wait to be sent or answered, so that a
        // server that is down never makes a program wait, nor grow without bound.
        std::size_t max_pending_bytes = 64 * 1024 * 1024;

        // Told of each batch lost, on the event loop's thread: the only way to learn why the
        // server takes nothing.
        std::function<void(const IlpFailure&)> on_failure{};
    };
}
