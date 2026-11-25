#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include <boost/asio/buffer.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/write.hpp>

#include <openssl/ssl.h>

#include "tls_test_utils.h"

namespace scoof::test {
    // A Redis server on the loopback addresses, on its own thread, for tests of Redis clients:
    // it speaks enough RESP3 for them (HELLO, PING, SELECT, CLIENT, GET, SET, DEL, INCR, the
    // subscriptions, and streams read one key at a time: XADD, XRANGE, XREVRANGE and XREAD,
    // whose BLOCK holds back the connection's later commands, as Redis does), records every
    // command, and answers as a script says, for commands the script takes. Over TCP, or TLS with the certificate given, recording the name each
    // client sent with SNI.
    //
    // Every member may be called from any thread; the script runs on the server's.
    class RedisTestServer final {
    public:
        struct Command final {
            std::size_t connection; // 0 for the first accepted, and so on
            std::vector<std::string> args; // the name first, as sent
        };

        // Writes `bytes`, a whole RESP3 reply or several.
        struct Send final {
            std::string bytes;
        };
        // Never answers.
        struct Hang final {};
        // Closes the connection without answering.
        struct Drop final {};
        using Answer = std::variant<Send, Hang, Drop>;
        // The answer to a command, or none for the built-in one.
        using Script = std::function<std::optional<Answer>(const Command&)>;

        explicit RedisTestServer(Script script = {}):
            _script(std::move(script)) {
            listen();
        }

        RedisTestServer(const Certificate& certificate, Script script = {}):
            _script(std::move(script)),
            _tls(std::in_place, boost::asio::ssl::context::tls_server) {
            _tls->use_certificate_chain(boost::asio::buffer(certificate.cert_pem));
            _tls->use_private_key(boost::asio::buffer(certificate.key_pem), boost::asio::ssl::context::pem);
            if (SSL_CTX_set_tlsext_servername_arg(_tls->native_handle(), this) != 1 ||
                SSL_CTX_set_tlsext_servername_callback(_tls->native_handle(), on_server_name) != 1) {
                throw std::runtime_error("SSL_CTX_set_tlsext_servername_callback");
            }
            listen();
        }

        ~RedisTestServer() {
            _io.stop();
        }

        RedisTestServer(const RedisTestServer&) = delete;
        RedisTestServer& operator=(const RedisTestServer&) = delete;

        [[nodiscard]]
        std::string port() const {
            return std::to_string(_port);
        }

        // Connections accepted, whether or not their TLS handshake completed.
        [[nodiscard]]
        std::size_t connections() const {
            const std::lock_guard lock(_mutex);
            return _accepted;
        }

        [[nodiscard]]
        std::vector<Command> commands() const {
            const std::lock_guard lock(_mutex);
            return _commands;
        }

        // The commands of that name, as sent; the name is compared ignoring case.
        [[nodiscard]]
        std::vector<Command> commands(const std::string_view name) const {
            std::vector<Command> result;
            for (auto& command: commands()) {
                if (upper(command.args.front()) == upper(name)) {
                    result.push_back(std::move(command));
                }
            }
            return result;
        }

        // The names clients sent with SNI, one for each handshake that sent one.
        [[nodiscard]]
        std::vector<std::string> server_names() const {
            const std::lock_guard lock(_mutex);
            return _server_names;
        }

        // Publishes `payload` on `channel` to every connection subscribed to it, by name or
        // by a pattern, of which only '*' is understood.
        void publish(std::string channel, std::string payload) {
            boost::asio::post(_io, [this, channel = std::move(channel), payload = std::move(payload)] {
                for (const auto& connection: _open) {
                    if (connection->channels.contains(channel)) {
                        write(connection, push({bulk("message"), bulk(channel), bulk(payload)}));
                    }
                    for (const auto& pattern: connection->patterns) {
                        if (matches(pattern, channel)) {
                            write(connection, push({bulk("pmessage"), bulk(pattern), bulk(channel), bulk(payload)}));
                        }
                    }
                }
            });
        }

        // Adds an entry to the stream at `key`, with the next ID, as XADD with "*" does.
        void add(std::string key, std::vector<std::string> fields) {
            boost::asio::post(_io, [this, key = std::move(key), fields = std::move(fields)]() mutable {
                const auto id = append(key, std::move(fields));
                const std::lock_guard lock(_mutex);
                _added.push_back(id);
            });
        }

        // The IDs of the entries add() made, in order.
        [[nodiscard]]
        std::vector<std::string> added() const {
            const std::lock_guard lock(_mutex);
            return _added;
        }

        // Writes `bytes` as they are on the latest connection.
        void send(std::string bytes) {
            boost::asio::post(_io, [this, bytes = std::move(bytes)]() mutable {
                if (!_open.empty()) {
                    write(_open.back(), std::move(bytes));
                }
            });
        }

        // Closes the latest connection, as a broken link would.
        void drop() {
            boost::asio::post(_io, [this] {
                if (!_open.empty()) {
                    close(_open.back());
                }
            });
        }

        // RESP3 of a blob string, an array of encoded elements, and a push of them.
        [[nodiscard]]
        static std::string bulk(const std::string_view text) {
            return "$" + std::to_string(text.size()) + "\r\n" + std::string(text) + "\r\n";
        }

        [[nodiscard]]
        static std::string array(const std::vector<std::string>& elements) {
            return aggregate('*', elements);
        }

        [[nodiscard]]
        static std::string push(const std::vector<std::string>& elements) {
            return aggregate('>', elements);
        }

    private:
        using tcp = boost::asio::ip::tcp;
        using error_code = boost::system::error_code;

        // A stream entry's ID: milliseconds, then a sequence number.
        using Id = std::pair<std::uint64_t, std::uint64_t>;

        struct Entry final {
            Id id;
            std::vector<std::string> fields;
        };

        struct Waiter final {
            std::string key;
            Id after;
            std::size_t count;
            std::shared_ptr<boost::asio::steady_timer> timer;
        };

        struct Connection final {
            std::size_t index{0};
            std::optional<tcp::socket> plain;
            std::optional<boost::asio::ssl::stream<tcp::socket>> secure;
            std::array<char, 4096> chunk{};
            std::string input;
            std::deque<std::string> outbox;
            std::set<std::string> channels;
            std::set<std::string> patterns;
            bool open{true};
            // An XREAD with BLOCK waiting for entries; the connection's later commands wait too.
            std::optional<Waiter> waiter;
        };
        using ConnectionPtr = std::shared_ptr<Connection>;

        void listen() {
            auto loopback = listen_on_loopback(_io);
            _acceptors = std::move(loopback.acceptors);
            _port = loopback.port;
            for (auto& acceptor: _acceptors) {
                accept(acceptor);
            }
            _thread = std::jthread([this] { _io.run(); });
        }

        static int on_server_name(SSL* ssl, int*, void* arg) {
            auto* self = static_cast<RedisTestServer*>(arg);
            if (const char* name = SSL_get_servername(ssl, TLSEXT_NAMETYPE_host_name)) {
                const std::lock_guard lock(self->_mutex);
                self->_server_names.emplace_back(name);
            }
            return SSL_TLSEXT_ERR_OK;
        }

        // Calls `work` with the connection's stream, TLS or not.
        template<typename Work>
        static void with_stream(Connection& connection, Work&& work) {
            if (connection.secure) {
                work(*connection.secure);
            } else {
                work(*connection.plain);
            }
        }

        void accept(tcp::acceptor& acceptor) {
            acceptor.async_accept([this, &acceptor](const error_code ec, tcp::socket socket) {
                if (ec) {
                    return;
                }
                auto connection = std::make_shared<Connection>();
                {
                    const std::lock_guard lock(_mutex);
                    connection->index = _accepted++;
                }
                _open.push_back(connection);
                if (_tls) {
                    connection->secure.emplace(std::move(socket), *_tls);
                    connection->secure->async_handshake(boost::asio::ssl::stream_base::server, [this, connection](const error_code handshake_ec) {
                        if (!handshake_ec) {
                            read(connection);
                        }
                    });
                } else {
                    connection->plain.emplace(std::move(socket));
                    read(connection);
                }
                accept(acceptor);
            });
        }

        void read(const ConnectionPtr& connection) {
            with_stream(*connection, [&](auto& stream) {
                stream.async_read_some(boost::asio::buffer(connection->chunk), [this, connection](const error_code ec, const std::size_t size) {
                    if (ec || !connection->open) {
                        return;
                    }
                    connection->input.append(connection->chunk.data(), size);
                    process(connection);
                    if (connection->open) {
                        read(connection);
                    }
                });
            });
        }

        // Answers the commands that have come whole, in order, until one blocks.
        void process(const ConnectionPtr& connection) {
            while (connection->open && !connection->waiter) {
                auto args = take_command(connection->input);
                if (!args) {
                    return;
                }
                answer(connection, std::move(*args));
            }
        }

        void answer(const ConnectionPtr& connection, std::vector<std::string> args) {
            Command command{.connection = connection->index, .args = std::move(args)};
            {
                const std::lock_guard lock(_mutex);
                _commands.push_back(command);
            }
            const auto scripted = _script ? _script(command) : std::nullopt;
            if (!scripted) {
                write(connection, built_in(connection, command.args));
                return;
            }
            if (const auto* send = std::get_if<Send>(&*scripted)) {
                write(connection, send->bytes);
            } else if (std::holds_alternative<Drop>(*scripted)) {
                close(connection);
            }
        }

        // The built-in answer; empty for an XREAD that blocks, which answers later.
        std::string built_in(const ConnectionPtr& pointer, const std::vector<std::string>& args) {
            auto& connection = *pointer;
            const auto name = upper(args.front());
            if (name == "HELLO") {
                return "%1\r\n" + bulk("server") + bulk("redis");
            }
            if (name == "PING") {
                return args.size() > 1 ? bulk(args[1]) : "+PONG\r\n";
            }
            if (name == "SELECT" || name == "CLIENT" || name == "AUTH") {
                return "+OK\r\n";
            }
            if (name == "SET" && args.size() >= 3) {
                _keys[args[1]] = args[2];
                return "+OK\r\n";
            }
            if (name == "GET" && args.size() == 2) {
                const auto found = _keys.find(args[1]);
                return found == _keys.end() ? "_\r\n" : bulk(found->second);
            }
            if (name == "DEL") {
                std::size_t removed = 0;
                for (std::size_t i = 1; i < args.size(); ++i) {
                    removed += _keys.erase(args[i]);
                }
                return ":" + std::to_string(removed) + "\r\n";
            }
            if (name == "INCR" && args.size() == 2) {
                std::int64_t value = 0;
                if (const auto found = _keys.find(args[1]); found != _keys.end()) {
                    const auto& text = found->second;
                    if (std::from_chars(text.data(), text.data() + text.size(), value).ec != std::errc{}) {
                        return "-ERR value is not an integer or out of range\r\n";
                    }
                }
                _keys[args[1]] = std::to_string(++value);
                return ":" + std::to_string(value) + "\r\n";
            }
            if (name == "SUBSCRIBE" || name == "UNSUBSCRIBE" || name == "PSUBSCRIBE" || name == "PUNSUBSCRIBE") {
                const bool pattern = name.front() == 'P';
                const bool add = name.find("UN") == std::string::npos;
                auto& names = pattern ? connection.patterns : connection.channels;
                std::string reply;
                for (std::size_t i = 1; i < args.size(); ++i) {
                    if (add) {
                        names.insert(args[i]);
                    } else {
                        names.erase(args[i]);
                    }
                    const auto count = connection.channels.size() + connection.patterns.size();
                    std::string kind = name;
                    for (auto& c: kind) {
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    }
                    reply += push({bulk(kind), bulk(args[i]), ":" + std::to_string(count) + "\r\n"});
                }
                return reply;
            }
            if (name == "XADD" || name == "XRANGE" || name == "XREVRANGE" || name == "XREAD") {
                return stream_command(pointer, name, args);
            }
            return "-ERR unknown command '" + args.front() + "'\r\n";
        }

        std::string stream_command(const ConnectionPtr& connection, const std::string& name, const std::vector<std::string>& args) {
            const std::string syntax = "-ERR syntax error\r\n";
            if (name == "XADD") {
                // XADD key [MAXLEN [~|=] n] * field value [field value ...]
                std::size_t i = 2;
                std::optional<std::size_t> max_length;
                if (i < args.size() && upper(args[i]) == "MAXLEN") {
                    ++i;
                    if (i < args.size() && (args[i] == "~" || args[i] == "=")) {
                        ++i;
                    }
                    if (i >= args.size()) {
                        return syntax;
                    }
                    max_length = number(args[i++]);
                }
                if (i >= args.size() || args[i] != "*" || args.size() - i - 1 == 0 || (args.size() - i - 1) % 2 != 0) {
                    return syntax;
                }
                const auto id = append(args[1], {args.begin() + static_cast<std::ptrdiff_t>(i + 1), args.end()});
                auto& entries = _streams[args[1]];
                if (max_length && entries.size() > *max_length) {
                    entries.erase(entries.begin(), entries.end() - static_cast<std::ptrdiff_t>(*max_length));
                }
                return bulk(id);
            }

            if (name == "XRANGE" || name == "XREVRANGE") {
                // XRANGE key start end [COUNT n]; XREVRANGE key end start [COUNT n]
                if (args.size() != 4 && args.size() != 6) {
                    return syntax;
                }
                const bool reverse = name == "XREVRANGE";
                const auto& low = reverse ? args[3] : args[2];
                const auto& high = reverse ? args[2] : args[3];
                const bool exclusive = low.front() == '(';
                const std::size_t count = args.size() == 6 ? number(args[5]) : std::numeric_limits<std::size_t>::max();
                const auto from = low == "-" ? Id{0, 0} : parse_id(exclusive ? std::string_view(low).substr(1) : std::string_view(low), 0);
                const auto to = high == "+" ? Id{max(), max()} : parse_id(high, max());

                std::vector<std::string> result;
                const auto take = [&](const Entry& entry) {
                    const bool above = exclusive ? entry.id > from : entry.id >= from;
                    if (above && entry.id <= to && result.size() < count) {
                        result.push_back(encode(entry));
                    }
                };
                const auto& entries = _streams[args[1]];
                if (reverse) {
                    std::for_each(entries.rbegin(), entries.rend(), take);
                } else {
                    std::for_each(entries.begin(), entries.end(), take);
                }
                return array(result);
            }

            // XREAD [COUNT n] [BLOCK ms] STREAMS key id, of one key only.
            std::size_t count = std::numeric_limits<std::size_t>::max();
            std::optional<std::size_t> block;
            std::size_t i = 1;
            for (; i < args.size() && upper(args[i]) != "STREAMS"; i += 2) {
                if (i + 1 >= args.size()) {
                    return syntax;
                }
                if (upper(args[i]) == "COUNT") {
                    count = number(args[i + 1]);
                } else if (upper(args[i]) == "BLOCK") {
                    block = number(args[i + 1]);
                } else {
                    return syntax;
                }
            }
            if (i + 3 != args.size()) {
                return syntax;
            }
            const auto& key = args[i + 1];
            const auto after = args[i + 2] == "$" ? last_id(key) : parse_id(args[i + 2], 0);
            if (auto found = read_after(key, after, count); !found.empty()) {
                return found;
            }
            if (!block) {
                return "_\r\n";
            }

            connection->waiter = Waiter{.key = key, .after = after, .count = count, .timer = {}};
            if (*block > 0) {
                auto timer = std::make_shared<boost::asio::steady_timer>(_io, std::chrono::milliseconds(*block));
                timer->async_wait([this, connection](const error_code ec) {
                    if (ec || !connection->open || !connection->waiter) {
                        return;
                    }
                    connection->waiter.reset();
                    write(connection, "_\r\n");
                    process(connection);
                });
                connection->waiter->timer = std::move(timer);
            }
            return {};
        }

        // The reply of XREAD of the entries after `after`, at most `count`; empty when none.
        std::string read_after(const std::string& key, const Id after, const std::size_t count) {
            std::vector<std::string> found;
            for (const auto& entry: _streams[key]) {
                if (entry.id > after && found.size() < count) {
                    found.push_back(encode(entry));
                }
            }
            if (found.empty()) {
                return {};
            }
            return "%1\r\n" + bulk(key) + array(found);
        }

        // Adds an entry, answers the XREADs waiting for one, and returns its ID.
        std::string append(const std::string& key, std::vector<std::string> fields) {
            auto& entries = _streams[key];
            const Id id{entries.empty() ? 1 : entries.back().id.first + 1, 0};
            entries.push_back({.id = id, .fields = std::move(fields)});

            for (const auto& connection: std::vector(_open)) {
                if (!connection->waiter || connection->waiter->key != key) {
                    continue;
                }
                auto found = read_after(key, connection->waiter->after, connection->waiter->count);
                if (found.empty()) {
                    continue;
                }
                if (connection->waiter->timer) {
                    connection->waiter->timer->cancel();
                }
                connection->waiter.reset();
                write(connection, std::move(found));
                process(connection);
            }
            return to_string(id);
        }

        Id last_id(const std::string& key) {
            const auto& entries = _streams[key];
            return entries.empty() ? Id{0, 0} : entries.back().id;
        }

        static std::string encode(const Entry& entry) {
            std::vector<std::string> fields;
            for (const auto& field: entry.fields) {
                fields.push_back(bulk(field));
            }
            return array({bulk(to_string(entry.id)), array(fields)});
        }

        static std::uint64_t max() {
            return std::numeric_limits<std::uint64_t>::max();
        }

        static std::size_t number(const std::string_view text) {
            std::size_t value = 0;
            if (std::from_chars(text.data(), text.data() + text.size(), value).ec != std::errc{}) {
                throw std::runtime_error("not a number: " + std::string(text));
            }
            return value;
        }

        // "ms-seq", or "ms" with `sequence` for the sequence.
        static Id parse_id(const std::string_view text, const std::uint64_t sequence) {
            const auto dash = text.find('-');
            if (dash == std::string_view::npos) {
                return {number(text), sequence};
            }
            return {number(text.substr(0, dash)), number(text.substr(dash + 1))};
        }

        static std::string to_string(const Id id) {
            return std::to_string(id.first) + "-" + std::to_string(id.second);
        }


        void write(const ConnectionPtr& connection, std::string bytes) {
            if (!connection->open || bytes.empty()) {
                return;
            }
            connection->outbox.push_back(std::move(bytes));
            if (connection->outbox.size() == 1) {
                write_front(connection);
            }
        }

        void write_front(const ConnectionPtr& connection) {
            with_stream(*connection, [&](auto& stream) {
                boost::asio::async_write(stream, boost::asio::buffer(connection->outbox.front()), [this, connection](const error_code ec, std::size_t) {
                    if (ec || !connection->open) {
                        return;
                    }
                    connection->outbox.pop_front();
                    if (!connection->outbox.empty()) {
                        write_front(connection);
                    }
                });
            });
        }

        void close(const ConnectionPtr& connection) {
            connection->open = false;
            error_code ignored;
            if (connection->secure) {
                connection->secure->next_layer().close(ignored);
            } else {
                connection->plain->close(ignored);
            }
            std::erase(_open, connection);
        }

        // Takes the command at the front of `input` off it, once it has come whole: an array of
        // blob strings, as clients send them.
        [[nodiscard]]
        static std::optional<std::vector<std::string>> take_command(std::string& input) {
            std::size_t position = 0;
            const auto header = [&](const char type) -> std::optional<std::size_t> {
                const auto end = input.find("\r\n", position);
                if (end == std::string::npos) {
                    return std::nullopt;
                }
                if (input[position] != type) {
                    throw std::runtime_error("not a RESP command: " + input);
                }
                std::size_t value = 0;
                if (std::from_chars(input.data() + position + 1, input.data() + end, value).ec != std::errc{}) {
                    throw std::runtime_error("not a RESP length: " + input);
                }
                position = end + 2;
                return value;
            };

            if (input.empty()) {
                return std::nullopt;
            }
            const auto count = header('*');
            if (!count) {
                return std::nullopt;
            }
            std::vector<std::string> args;
            for (std::size_t i = 0; i < *count; ++i) {
                if (position >= input.size()) {
                    return std::nullopt;
                }
                const auto size = header('$');
                if (!size || position + *size + 2 > input.size()) {
                    return std::nullopt;
                }
                args.push_back(input.substr(position, *size));
                position += *size + 2;
            }
            input.erase(0, position);
            return args;
        }

        static std::string aggregate(const char type, const std::vector<std::string>& elements) {
            std::string result = type + std::to_string(elements.size()) + "\r\n";
            for (const auto& element: elements) {
                result += element;
            }
            return result;
        }

        static std::string upper(std::string_view text) {
            std::string result(text);
            for (auto& c: result) {
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
            return result;
        }

        // Whether `text` matches `pattern`, in which '*' stands for any characters.
        static bool matches(const std::string_view pattern, const std::string_view text) {
            if (pattern.empty()) {
                return text.empty();
            }
            if (pattern.front() == '*') {
                for (std::size_t skip = 0; skip <= text.size(); ++skip) {
                    if (matches(pattern.substr(1), text.substr(skip))) {
                        return true;
                    }
                }
                return false;
            }
            return !text.empty() && pattern.front() == text.front() && matches(pattern.substr(1), text.substr(1));
        }

        Script _script;
        boost::asio::io_context _io;
        std::optional<boost::asio::ssl::context> _tls;
        std::vector<tcp::acceptor> _acceptors;
        boost::asio::ip::port_type _port{};
        std::vector<ConnectionPtr> _open;
        std::map<std::string, std::string> _keys;
        std::map<std::string, std::vector<Entry>> _streams;

        mutable std::mutex _mutex;
        std::size_t _accepted{0};
        std::vector<Command> _commands;
        std::vector<std::string> _server_names;
        std::vector<std::string> _added;

        std::jthread _thread; // last, so it is joined before the rest is destroyed
    };
}
