#pragma once

#include "connect/https/HttpsHandler.h"
#include "connect/https/message/HttpsRequest.h"

namespace scoof::https {
    namespace detail {
        class Session;
    }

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
