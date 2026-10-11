#pragma once

#include <memory>
#include <utility>

namespace scoof::io::detail {
    // A client's hold on its session: counts the client against the context it was made on, and
    // abandons the session when let go of, so that nothing calls back afterwards. The handlers
    // still pending keep the session itself alive until they have run.
    //
    // `Session` has context(), the ContextImpl it runs on, and abandon().
    template<typename Session>
    class SessionHandle final {
    public:
        explicit SessionHandle(std::shared_ptr<Session> session) noexcept:
            _session(std::move(session)) {
            ++_session->context().clients;
        }

        ~SessionHandle() {
            reset();
        }

        SessionHandle(SessionHandle&& other) noexcept = default;

        SessionHandle& operator=(SessionHandle&& other) noexcept {
            if (this != &other) {
                reset();
                _session = std::move(other._session);
            }
            return *this;
        }

        SessionHandle(const SessionHandle&) = delete;
        SessionHandle& operator=(const SessionHandle&) = delete;

        [[nodiscard]]
        Session* operator->() const noexcept {
            return _session.get();
        }

        // For handlers posted to the loop, which must keep the session alive.
        [[nodiscard]]
        const std::shared_ptr<Session>& shared() const noexcept {
            return _session;
        }

    private:
        void reset() noexcept {
            if (!_session) {
                return;
            }
            _session->abandon();
            --_session->context().clients;
            _session.reset();
        }

        std::shared_ptr<Session> _session;
    };
}
