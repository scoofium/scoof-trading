#pragma once

#include <string_view>

namespace scoof::ws {
    namespace detail {
        class Session;
    }

    // The connection a callback runs for: how a callback sends and closes without having to
    // reach the WSClient. Valid only during the call it was passed to, and only on the loop's
    // thread; anywhere else, use the WSClient.
    class WSConnection final {
    public:
        // As WSClient::send(), without its check for which thread calls it.
        void send(std::string_view text) const;

        // As WSClient::close().
        void close() const;

    private:
        friend class detail::Session;

        explicit WSConnection(detail::Session& session) noexcept:
            _session(&session) {}

        detail::Session* _session;
    };
}
