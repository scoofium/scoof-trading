#pragma once

#include <expected>
#include <functional>

#include "HttpsFailure.h"
#include "HttpsRequest.h"
#include "HttpsResponse.h"

namespace scoof::https {
    namespace detail {
        class Session;
    }

    class HttpsConnection;

    using HttpsResult = std::expected<HttpsResponse, HttpsFailure>;
    // Called with the response, or why there is none, and the connection to make more requests on.
    using HttpsHandler = std::move_only_function<void(HttpsResult, HttpsConnection)>;

    // The client a handler runs for: how a handler makes the next request, or closes, without
    // having to reach the HttpsClient. Valid only during the call it was passed to, and only on
    // the loop's thread; anywhere else, use the HttpsClient.
    class HttpsConnection final {
    public:
        // As HttpsClient::request(), without its check for which thread calls it.
        void request(HttpsRequest request, HttpsHandler handler) const;

        // As HttpsClient::close().
        void close() const;

    private:
        friend class detail::Session;

        explicit HttpsConnection(detail::Session& session) noexcept:
            _session(&session) {}

        detail::Session* _session;
    };
}
