#include "connect/redis/details/Session.h"

#include <format>
#include <iterator>
#include <string_view>
#include <utility>

#include <boost/asio/bind_cancellation_slot.hpp>
#include <boost/asio/cancellation_type.hpp>
#include <boost/asio/error.hpp>
#include <boost/asio/post.hpp>
#include <boost/redis/ignore.hpp>
#include <boost/redis/logger.hpp>
#include <boost/redis/operation.hpp>
#include <boost/redis/resp3/type.hpp>

#include "connect/redis/message/RedisReplies.h"

namespace scoof::redis::detail {
    namespace asio = boost::asio;
    namespace resp3 = boost::redis::resp3;

    namespace {
        RedisType to_type(const resp3::type type) noexcept {
            switch (type) {
                case resp3::type::array:                return RedisType::array;
                case resp3::type::push:                 return RedisType::push;
                case resp3::type::set:                  return RedisType::set;
                case resp3::type::map:                  return RedisType::map;
                case resp3::type::attribute:            return RedisType::attribute;
                case resp3::type::simple_string:        return RedisType::simple_string;
                case resp3::type::simple_error:         return RedisType::simple_error;
                case resp3::type::number:               return RedisType::number;
                case resp3::type::doublean:             return RedisType::doublean;
                case resp3::type::boolean:              return RedisType::boolean;
                case resp3::type::big_number:           return RedisType::big_number;
                case resp3::type::null:                 return RedisType::null;
                case resp3::type::blob_error:           return RedisType::blob_error;
                case resp3::type::verbatim_string:      return RedisType::verbatim_string;
                case resp3::type::blob_string:          return RedisType::blob_string;
                case resp3::type::streamed_string:      return RedisType::streamed_string;
                case resp3::type::streamed_string_part: return RedisType::streamed_string_part;
                case resp3::type::invalid:              break;
            }
            // The parser never makes a node of no type.
            return RedisType::null;
        }

        // The nodes of `tree`, viewing its strings.
        std::vector<RedisNode> to_nodes(const resp3::flat_tree& tree) {
            std::vector<RedisNode> nodes;
            nodes.reserve(tree.size());
            for (const auto& node: tree) {
                nodes.push_back({.type = to_type(node.data_type), .size = node.aggregate_size, .depth = node.depth, .value = node.value});
            }
            return nodes;
        }

        boost::redis::config make_config(const RedisEndpoint& endpoint, const RedisOptions& options) {
            boost::redis::config config;
            config.addr = {.host = endpoint.host, .port = endpoint.port};
            config.use_ssl = options.tls;

            // A setup request of its own, rather than the deprecated fields Boost.Redis would
            // make it of: HELLO, with the credentials and the client's name, then SELECT.
            config.use_setup = true;
            config.setup.clear();
            if (options.password.empty()) {
                if (options.client_name.empty()) {
                    config.setup.hello();
                } else {
                    config.setup.hello_setname(options.client_name);
                }
            } else if (options.client_name.empty()) {
                config.setup.hello(options.username, options.password);
            } else {
                config.setup.hello_setname(options.username, options.password, options.client_name);
            }
            if (options.database != 0) {
                config.setup.push("SELECT", options.database);
            }

            config.resolve_timeout = options.connect_timeout;
            config.connect_timeout = options.connect_timeout;
            config.ssl_handshake_timeout = options.connect_timeout;
            config.health_check_interval = options.health_check_interval;
            config.reconnect_wait_interval = options.reconnect_wait;
            config.max_read_size = options.max_read_size;
            return config;
        }

        // Boost.Redis logs to stderr unless told otherwise, and nothing here prints.
        boost::redis::logger make_logger(const RedisOptions& options) {
            using level = boost::redis::logger::level;
            if (!options.log) {
                return {level::disabled};
            }
            return {level::info, [log = options.log](level, const std::string_view line) { log(line); }};
        }
    }

    Session::Session(io::detail::ContextImpl& context, const RedisEndpoint& endpoint, RedisOptions options, asio::ssl::context tls):
        _context(context),
        _io(context.io),
        _options(std::move(options)),
        _config(make_config(endpoint, _options)),
        _connection(_io.get_executor(), std::move(tls), make_logger(_options)) {}

    void Session::start() {
        if (_closed) {
            return;
        }
        _connection.set_receive_response(_pushes);
        // Runs until close(): Boost.Redis connects again whenever the connection is lost.
        _connection.async_run(_config, [self = shared_from_this()](const error_code ec) {
            if (!self->_closed && self->_options.log) {
                self->_options.log(std::format("Redis client stopped: {}", ec.message()));
            }
        });
        receive();
    }

    void Session::execute(RedisRequest request, RedisHandler handler) {
        if (_closed) {
            fail_soon(std::move(handler), errc::aborted);
            return;
        }
        if (request.empty()) {
            asio::post(_io, [self = shared_from_this(), handler = std::move(handler)]() mutable {
                if (!self->_abandoned) {
                    handler(RedisReplies{});
                }
            });
            return;
        }

        auto pending = std::make_shared<Pending>(_io);
        for (std::size_t i = 0; i < request.commands(); ++i) {
            const auto command = request.command(i);
            // Boost.Redis drops a command whose range of arguments is empty.
            if (command.size() == 1) {
                pending->request.push(command.front());
            } else {
                pending->request.push_range(command.front(), std::next(command.begin()), command.end());
            }
        }
        pending->handler = std::move(handler);
        pending->position = _pending.insert(_pending.end(), pending);

        pending->timer.expires_after(_options.request_timeout);
        pending->timer.async_wait([pending](const error_code ec) {
            if (ec || pending->done) {
                return;
            }
            pending->outcome = Outcome::timed_out;
            pending->cancel.emit(asio::cancellation_type::terminal);
        });

        _connection.async_exec(pending->request, pending->replies, asio::bind_cancellation_slot(pending->cancel.slot(), [self = shared_from_this(), pending](const error_code ec, std::size_t) {
            self->on_executed(pending, ec);
        }));
    }

    void Session::on_executed(const std::shared_ptr<Pending>& pending, const error_code ec) {
        pending->done = true;
        pending->timer.cancel();
        _pending.erase(pending->position);
        if (_abandoned) {
            return;
        }

        if (!ec) {
            // Moving the tree keeps its strings where they are, so the nodes made of it view
            // them where the replies keep them.
            auto storage = std::make_shared<const resp3::flat_tree>(std::move(pending->replies));
            auto nodes = to_nodes(*storage);
            pending->handler(RedisReplies(std::move(storage), std::move(nodes)));
            return;
        }

        // A request that is cancelled ends with operation_aborted, whatever cancelled it: the
        // timeout, close(), or the connection lost after the request was sent.
        auto error = errc::protocol_error;
        switch (pending->outcome) {
            case Outcome::timed_out:
                error = errc::timeout;
                break;
            case Outcome::aborted:
                error = errc::aborted;
                break;
            case Outcome::waiting:
                error = ec == asio::error::operation_aborted ? errc::connection_lost : errc::protocol_error;
                break;
        }
        pending->handler(std::unexpected(RedisFailure{.error = error, .cause = ec}));
    }

    void Session::fail_soon(RedisHandler handler, const errc error) {
        // Posted rather than called, so that a handler never runs inside execute().
        asio::post(_io, [self = shared_from_this(), handler = std::move(handler), error]() mutable {
            if (!self->_abandoned) {
                handler(std::unexpected(RedisFailure{.error = error}));
            }
        });
    }

    void Session::stop_all(const Outcome outcome) {
        // A request may end, and leave _pending, as soon as it is cancelled.
        const std::vector<std::shared_ptr<Pending>> pending(_pending.begin(), _pending.end());
        for (const auto& request: pending) {
            if (!request->done) {
                request->outcome = outcome;
                request->cancel.emit(asio::cancellation_type::terminal);
            }
        }
    }

    void Session::change(const Subscription subscription, std::vector<std::string> names) {
        if (_closed || names.empty()) {
            return;
        }
        // Through request::subscribe() and the others, which Boost.Redis keeps track of, so as
        // to subscribe again on each new connection. Not timed out: a subscription waits for
        // the connection, as it is only kept track of once it has been sent.
        auto request = std::make_shared<boost::redis::request>();
        switch (subscription) {
            case Subscription::subscribe:
                request->subscribe(names);
                break;
            case Subscription::unsubscribe:
                request->unsubscribe(names);
                break;
            case Subscription::psubscribe:
                request->psubscribe(names);
                break;
            case Subscription::punsubscribe:
                request->punsubscribe(names);
                break;
        }
        _connection.async_exec(*request, boost::redis::ignore, [self = shared_from_this(), request](const error_code ec, std::size_t) {
            if (ec && !self->_closed && self->_options.log) {
                self->_options.log(std::format("Redis subscription change failed: {}", ec.message()));
            }
        });
    }

    void Session::on_message(RedisMessageHandler handler) {
        _on_message = std::move(handler);
        ++_handlers_set;
    }

    void Session::close() {
        if (_closed) {
            return;
        }
        _closed = true;
        stop_all(Outcome::aborted);
        // Stops connecting, receiving, and the subscription changes not yet sent.
        _connection.cancel(boost::redis::operation::all);
    }

    void Session::abandon() {
        _abandoned = true;
        _on_message = nullptr;
        close();
    }

    void Session::receive() {
        _connection.async_receive2([self = shared_from_this()](const error_code ec) {
            self->on_received(ec);
        });
    }

    void Session::on_received(const error_code ec) {
        if (ec) {
            // Cancelled by close(); anything else stops the messages, which is worth saying.
            if (!_closed && _options.log) {
                _options.log(std::format("Redis client stopped receiving messages: {}", ec.message()));
            }
            return;
        }

        {
            const RedisReplies pushes(nullptr, to_nodes(_pushes));
            for (const auto& push: pushes) {
                if (_closed) {
                    break;
                }
                deliver(push);
            }
        }
        // Keeps a push still being read, which the next receive gives.
        _pushes.clear();

        if (!_closed) {
            receive();
        }
    }

    void Session::deliver(const RedisReply& push) {
        if (push.is_error()) {
            call_message(std::unexpected(push.text().error()));
            return;
        }
        if (push.type() != RedisType::push && push.type() != RedisType::array) {
            return;
        }

        // ["message", channel, payload], ["smessage", ...] of a sharded channel, or
        // ["pmessage", pattern, channel, payload]; the rest confirm subscriptions.
        const auto elements = push.elements();
        if (elements.empty()) {
            return;
        }
        const auto kind = elements.front().text();
        if (!kind) {
            return;
        }
        if ((*kind == "message" || *kind == "smessage") && elements.size() == 3) {
            const auto channel = elements[1].text();
            const auto payload = elements[2].text();
            if (channel && payload) {
                call_message(RedisMessage{.channel = *channel, .payload = *payload});
            }
        } else if (*kind == "pmessage" && elements.size() == 4) {
            const auto pattern = elements[1].text();
            const auto channel = elements[2].text();
            const auto payload = elements[3].text();
            if (pattern && channel && payload) {
                call_message(RedisMessage{.channel = *channel, .payload = *payload, .pattern = *pattern});
            }
        }
    }

    void Session::call_message(std::expected<RedisMessage, RedisFailure> message) {
        if (!_on_message) {
            return;
        }
        // Taken out while it runs, so that on_message() from inside it, or destroying the
        // client, does not destroy it as it runs; put back unless it was replaced.
        auto handler = std::move(_on_message);
        _on_message = nullptr;
        const std::size_t set = _handlers_set;
        handler(std::move(message));
        if (!_abandoned && _handlers_set == set) {
            _on_message = std::move(handler);
        }
    }
}
