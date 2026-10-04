#pragma once

#include <expected>
#include <functional>
#include <memory>
#include <system_error>

#include "HttpsEndpoint.h"
#include "HttpsFailure.h"
#include "HttpsOptions.h"
#include "HttpsRequest.h"
#include "HttpsResponse.h"
#include "io/IOContext.h"

namespace scoof::https {
    namespace detail {
        class Session;
    }

    using HttpsResult = std::expected<HttpsResponse, HttpsFailure>;
    using HttpsHandler = std::move_only_function<void(HttpsResult)>;

    // Asynchronous HTTPS client for one server (Boost.Beast + BoringSSL), over HTTP/1.1.
    //
    // The client runs on the IOContext it was made on, which it shares with other clients and
    // timers: nothing happens, and no handler runs, until the context's run() or poll() is
    // called, and handlers run on that thread. request() and close() only queue work, so they
    // may be called from any thread and from inside handlers.
    //
    // Destroying the client drops its requests without calling their handlers, so handlers may
    // refer to things destroyed with it. Destroy it on the context's thread, or while no thread
    // runs the context.
    //
    // Requests go out one at a time, in the order they were made, over one kept-alive
    // connection that is opened on the first request and reopened as needed. A server may
    // close an idle connection without notice; a request that then fails before any of its
    // response arrived is retried once on a new connection, but only if its method is
    // idempotent, since the server may have acted on it (a POST could place an order twice).
    //
    // The server certificate is checked against the host name and the CA certificates in
    // HttpsOptions if given, else the system CA store, falling back to Mozilla's CA
    // certificates built into the library when the system has none (as on Windows).
    class HttpsClient final {
    public:
        ~HttpsClient();

        HttpsClient(const HttpsClient&) = delete;
        HttpsClient& operator=(const HttpsClient&) = delete;
        HttpsClient(HttpsClient&&) noexcept;
        HttpsClient& operator=(HttpsClient&& other) noexcept;

        // Sets up TLS, loading the CA store on the calling thread unless a client of the same
        // CA settings has. Connects on the first request.
        //
        // Returns an error when TLS cannot be set up, e.g. the CA certificates in `options`
        // cannot be loaded, or SSL_CERT_FILE or SSL_CERT_DIR names something that does not
        // exist.
        [[nodiscard]]
        static std::expected<HttpsClient, std::error_code> create(const io::IOContext& context, HttpsEndpoint endpoint, HttpsOptions options = {});

        // Queues `request`. `handler` is called once, with the response or why there is none,
        // unless the client is destroyed first. After close(), requests fail at once with
        // errc::aborted.
        void request(HttpsRequest request, HttpsHandler handler) const;

        // Fails the request in flight and every queued one with errc::aborted, and closes the
        // connection.
        void close() const;

    private:
        explicit HttpsClient(std::shared_ptr<detail::Session> session) noexcept;

        // Drops the requests without calling back, and lets go of the session.
        void release() noexcept;

        std::shared_ptr<detail::Session> _session;
    };
}
