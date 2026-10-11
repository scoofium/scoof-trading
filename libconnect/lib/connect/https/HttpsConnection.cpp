#include "connect/https/HttpsConnection.h"

#include <cassert>
#include <utility>

#include "connect/https/details/Session.h"

namespace scoof::https {
    void HttpsConnection::request(HttpsRequest request, HttpsHandler handler) const {
        assert(_session->calling_back() && "an HttpsConnection used outside the handler it was passed to");
        _session->request(std::move(request), std::move(handler));
    }

    void HttpsConnection::close() const {
        assert(_session->calling_back() && "an HttpsConnection used outside the handler it was passed to");
        _session->close();
    }
}
