#pragma once

#include <expected>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "connect/io/IOContext.h"
#include "connect/io/details/SessionHandle.h"
#include "connect/redis/RedisEndpoint.h"
#include "connect/redis/RedisHandler.h"
#include "connect/redis/RedisMessageHandler.h"
#include "connect/redis/RedisOptions.h"
#include "connect/redis/message/RedisRequest.h"

namespace scoof::redis {
    namespace detail {
        class Session;
    }

    // Asynchronous Redis client for one server (Boost.Redis, RESP3, so Redis 6 or later),
    // over TCP or TLS.
    //
    // The client runs on the IOContext it was made on, which it shares with other clients and
    // timers: nothing happens, and no handler runs, until the context's run() or poll() is
    // called, and handlers run on that thread. Every member but the destructor only queues
    // work, so it may be called from any thread and from inside handlers.
    //
    // Destroying the client drops its requests without calling their handlers, so handlers may
    // refer to things destroyed with it. Destroy it on the context's thread, or while no thread
    // runs the context.
    //
    // One connection carries everything, opened as soon as the client is made and opened again
    // whenever it is lost, after RedisOptions::reconnect_wait. Requests go out in the order they
    // were made, pipelined: a request does not wait for the replies to those before it. One
    // made while there is no connection waits for one, until its timeout.
    //
    // A request that was sent when the connection was lost fails with errc::connection_lost
    // rather than being sent again: the server may have carried it out.
    //
    // The client subscribes to channels for as long as it lives, sending its subscriptions
    // again on each new connection; messages published while it was not connected are lost, as
    // Redis keeps none.
    //
    // Unlike the HTTPS and WebSocket clients, Nagle's algorithm is left on, as Boost.Redis makes
    // its sockets itself; a request rarely waits on it, since the server answers each at once.
    class RedisClient final {
    public:
        ~RedisClient();

        RedisClient(const RedisClient&) = delete;
        RedisClient& operator=(const RedisClient&) = delete;
        RedisClient(RedisClient&&) noexcept;
        RedisClient& operator=(RedisClient&&) noexcept;

        // Sets up TLS if asked for, loading the CA store on the calling thread, and starts
        // connecting.
        //
        // Returns an error when TLS cannot be set up, e.g. the CA certificates in `options`
        // cannot be loaded, or SSL_CERT_FILE or SSL_CERT_DIR names something that does not
        // exist.
        [[nodiscard]]
        static std::expected<RedisClient, std::error_code> create(const io::IOContext& context, RedisEndpoint endpoint, RedisOptions options = {});

        // Sends `request`. `handler` is called once, with a reply for each of its commands, or
        // why there are none, unless the client is destroyed first. After close(), requests
        // fail at once with errc::aborted.
        void execute(RedisRequest request, RedisHandler handler) const;

        // Subscribes to the channels named, or patterns of them, or stops; the server confirms
        // nothing but a refusal, which on_message()'s handler is given. Waits for a connection
        // rather than time out.
        void subscribe(std::vector<std::string> channels) const;
        void unsubscribe(std::vector<std::string> channels) const;
        void psubscribe(std::vector<std::string> patterns) const;
        void punsubscribe(std::vector<std::string> patterns) const;

        // Calls `handler` with each message published on the channels subscribed to, replacing
        // the handler before it. Messages that arrive while there is none are dropped, so set
        // it before subscribing.
        void on_message(RedisMessageHandler handler) const;

        // Fails every request still waiting with errc::aborted, stops the subscriptions and
        // closes the connection, for good.
        void close() const;

    private:
        explicit RedisClient(std::shared_ptr<detail::Session> session) noexcept;

        io::detail::SessionHandle<detail::Session> _session;
    };
}
