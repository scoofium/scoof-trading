#include "connect/ws/WSConnection.h"

#include <cassert>

#include <boost/asio/post.hpp>

#include "connect/ws/details/Session.h"

namespace scoof::ws {
    namespace asio = boost::asio;

    void WSConnection::send(const std::string_view text) const {
        assert(_session->calling_back() && "a WSConnection used outside the callback it was passed to");
        _session->send(text);
    }

    void WSConnection::close() const {
        assert(_session->calling_back() && "a WSConnection used outside the callback it was passed to");
        _session->request_close();
        asio::post(_session->io(), [session = _session->shared_from_this()] {
            session->close();
        });
    }
}
