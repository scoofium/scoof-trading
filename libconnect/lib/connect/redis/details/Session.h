#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <list>
#include <memory>
#include <string>
#include <vector>

#include <boost/asio/cancellation_signal.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ssl/context.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/redis/config.hpp>
#include <boost/redis/connection.hpp>
#include <boost/redis/request.hpp>
#include <boost/redis/resp3/flat_tree.hpp>

#include "connect/io/details/ContextImpl.h"
#include "connect/redis/RedisEndpoint.h"
#include "connect/redis/RedisHandler.h"
#include "connect/redis/RedisMessageHandler.h"
#include "connect/redis/RedisOptions.h"
#include "connect/redis/error/RedisError.h"
#include "connect/redis/message/RedisNode.h"
#include "connect/redis/message/RedisReply.h"
#include "connect/redis/message/RedisRequest.h"

namespace scoof::redis::detail {
    // The Boost.Redis connection, the requests waiting for their replies, and the subscriptions'
    // messages. Its handlers each hold a reference to it, so that it stays alive until the last
    // of them has run, even once the RedisClient is gone.
    class Session final: public std::enable_shared_from_this<Session> {
    public:
        // What a subscribe() of the client and the others do.
        enum class Subscription: std::uint8_t {
            subscribe,
            unsubscribe,
            psubscribe,
            punsubscribe,
        };

        Session(io::detail::ContextImpl& context, const RedisEndpoint& endpoint, RedisOptions options, boost::asio::ssl::context tls);

        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        [[nodiscard]]
        boost::asio::io_context& io() noexcept {
            return _io;
        }

        [[nodiscard]]
        io::detail::ContextImpl& context() noexcept {
            return _context;
        }

        // Starts connecting, and receiving what the server pushes; once, as soon as it is made,
        // since its handlers need shared_from_this().
        void start();

        // The client's members, from the event loop thread.
        void execute(RedisRequest request, RedisHandler handler);
        void change(Subscription subscription, std::vector<std::string> names);
        void on_message(RedisMessageHandler handler);
        void close();

        // Stops everything without calling back: the RedisClient is being destroyed.
        void abandon();

    private:
        using error_code = boost::system::error_code;

        // How a request that did not get its replies ended, which Boost.Redis reports the same
        // way: as cancelled.
        enum class Outcome: std::uint8_t {
            waiting,
            timed_out,
            aborted,
        };

        // A request, kept where it is until its replies arrive, as Boost.Redis refers to it and
        // to what it reads the replies into.
        struct Pending final {
            explicit Pending(boost::asio::io_context& io):
                timer(io) {}

            boost::redis::request request;
            boost::redis::resp3::flat_tree replies;
            boost::asio::steady_timer timer;   // the request's timeout
            boost::asio::cancellation_signal cancel; // what the timeout and close() stop it with
            RedisHandler handler;
            Outcome outcome{Outcome::waiting};
            bool done{false};
            std::list<std::shared_ptr<Pending>>::iterator position; // in _pending
        };

        void on_executed(const std::shared_ptr<Pending>& pending, error_code ec);

        // Calls `handler` with a failure on the loop, never inside execute().
        void fail_soon(RedisHandler handler, errc error);

        // Stops every request still waiting, as `outcome`.
        void stop_all(Outcome outcome);

        void receive();
        void on_received(error_code ec);
        // One push: a message, a subscription's confirmation, or a refused subscription.
        void deliver(const RedisReply& push);
        void call_message(std::expected<RedisMessage, RedisFailure> message);

        io::detail::ContextImpl& _context;
        boost::asio::io_context& _io;
        RedisOptions _options;
        boost::redis::config _config;
        // What the server pushes, read into by the connection, so made before it.
        boost::redis::resp3::flat_tree _pushes;
        boost::redis::connection _connection;

        std::list<std::shared_ptr<Pending>> _pending;
        RedisMessageHandler _on_message;
        std::size_t _handlers_set{0}; // on_message() calls, to tell whether one replaced the handler running
        bool _closed{false};
        bool _abandoned{false}; // closed by the client's destructor: no handler is called
    };
}
