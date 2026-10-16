#include "connect/redis/RedisClient.h"

#include <utility>

#include <boost/asio/post.hpp>

#include "connect/redis/details/RedisTls.h"
#include "connect/redis/details/Session.h"
#include "io/details/ContextImpl.h"

namespace scoof::redis {
    namespace asio = boost::asio;

    namespace {
        // Runs `work` on the session at once when on the loop's thread, else posts it there.
        template<typename Work>
        void on_loop(const std::shared_ptr<detail::Session>& session, Work work) {
            if (session->io().get_executor().running_in_this_thread()) {
                work(*session);
                return;
            }
            asio::post(session->io(), [session, work = std::move(work)]() mutable {
                work(*session);
            });
        }
    }

    RedisClient::RedisClient(std::shared_ptr<detail::Session> session) noexcept:
        _session(std::move(session)) {}

    RedisClient::~RedisClient() = default;
    RedisClient::RedisClient(RedisClient&&) noexcept = default;
    RedisClient& RedisClient::operator=(RedisClient&&) noexcept = default;

    std::expected<RedisClient, std::error_code> RedisClient::create(const io::IOContext& context, RedisEndpoint endpoint, RedisOptions options) {
        auto tls = detail::make_redis_tls(endpoint.host, options);
        if (!tls) {
            return std::unexpected(tls.error());
        }
        auto session = std::make_shared<detail::Session>(io::detail::impl_of(context), endpoint, std::move(options), std::move(*tls));
        // Started on the loop, as the connection is not to be used from two threads at once.
        on_loop(session, [](detail::Session& s) { s.start(); });
        return RedisClient(std::move(session));
    }

    void RedisClient::execute(RedisRequest request, RedisHandler handler) const {
        on_loop(_session.shared(), [request = std::move(request), handler = std::move(handler)](detail::Session& session) mutable {
            session.execute(std::move(request), std::move(handler));
        });
    }

    void RedisClient::subscribe(std::vector<std::string> channels) const {
        on_loop(_session.shared(), [channels = std::move(channels)](detail::Session& session) mutable {
            session.change(detail::Session::Subscription::subscribe, std::move(channels));
        });
    }

    void RedisClient::unsubscribe(std::vector<std::string> channels) const {
        on_loop(_session.shared(), [channels = std::move(channels)](detail::Session& session) mutable {
            session.change(detail::Session::Subscription::unsubscribe, std::move(channels));
        });
    }

    void RedisClient::psubscribe(std::vector<std::string> patterns) const {
        on_loop(_session.shared(), [patterns = std::move(patterns)](detail::Session& session) mutable {
            session.change(detail::Session::Subscription::psubscribe, std::move(patterns));
        });
    }

    void RedisClient::punsubscribe(std::vector<std::string> patterns) const {
        on_loop(_session.shared(), [patterns = std::move(patterns)](detail::Session& session) mutable {
            session.change(detail::Session::Subscription::punsubscribe, std::move(patterns));
        });
    }

    void RedisClient::on_message(RedisMessageHandler handler) const {
        on_loop(_session.shared(), [handler = std::move(handler)](detail::Session& session) mutable {
            session.on_message(std::move(handler));
        });
    }

    void RedisClient::close() const {
        on_loop(_session.shared(), [](detail::Session& session) { session.close(); });
    }
}
