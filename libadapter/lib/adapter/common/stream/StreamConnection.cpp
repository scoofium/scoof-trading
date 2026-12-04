#include "adapter/common/stream/StreamConnection.h"

#include <algorithm>
#include <random>
#include <string>
#include <utility>

#include "connect/ws/WSConnection.h"

namespace scoof::adapter {
    namespace {
        // Removes `topic` from `topics`; whether it was there.
        bool remove(std::vector<std::string>& topics, const std::string_view topic) {
            const auto it = std::ranges::find(topics, topic);
            if (it == topics.end()) {
                return false;
            }
            topics.erase(it);
            return true;
        }

        // Calls `send` with each part of `topics` of at most `batch`.
        template<typename Send>
        void for_batches(const std::vector<std::string>& topics, const std::size_t batch, Send&& send) {
            const std::size_t size = std::max<std::size_t>(batch, 1);
            for (std::size_t first = 0; first < topics.size(); first += size) {
                send(std::span<const std::string>(topics.data() + first, std::min(size, topics.size() - first)));
            }
        }
    }

    StreamConnection::StreamConnection(const io::IOContext& context, ws::WSEndpoint endpoint, StreamProtocol protocol, StreamCallbacks callbacks, StreamOptions options):
        _context(context),
        _endpoint(std::move(endpoint)),
        _protocol(std::move(protocol)),
        _callbacks(std::move(callbacks)),
        _options(std::move(options)),
        _backoff(_options.backoff, _options.seed.value_or(std::random_device{}())) {}

    StreamConnection::StreamConnection(const io::IOContext& context, EndpointSource source, StreamProtocol protocol, StreamCallbacks callbacks, StreamOptions options):
        StreamConnection(context, ws::WSEndpoint{}, std::move(protocol), std::move(callbacks), std::move(options)) {
        _source = std::move(source);
    }

    // The client goes first, without calling back; then the timers, which cancel theirs.
    StreamConnection::~StreamConnection() {
        _client.reset();
    }

    void StreamConnection::start() {
        if (_state != State::Stopped) {
            return;
        }
        _backoff.reset();
        connect();
    }

    void StreamConnection::stop() {
        _state = State::Stopped;
        ++_lookup; // a lookup under way finds it stopped
        _ping.cancel();
        _reconnect.cancel();
        _flush.cancel();
        _to_subscribe.clear();
        _to_unsubscribe.clear();
        _requests.clear();
        if (_client) {
            _client->close(); // its on_close finds the connection stopped, and only lets it go
        }
    }

    void StreamConnection::subscribe(const std::string_view topic) {
        const auto it = _topics.find(topic);
        if (it != _topics.end()) {
            ++it->second;
            return;
        }
        _topics.emplace(CString<>(topic), 1);
        if (_state == State::Ready) {
            // Still subscribed when an unsubscribe has yet to go out.
            if (!remove(_to_unsubscribe, topic)) {
                _to_subscribe.emplace_back(topic);
            }
            flush_soon();
        }
    }

    void StreamConnection::unsubscribe(const std::string_view topic) {
        const auto it = _topics.find(topic);
        if (it == _topics.end()) {
            return;
        }
        if (--it->second != 0) {
            return;
        }
        _topics.erase(it);
        if (_state == State::Ready) {
            // Never subscribed when the subscribe has yet to go out.
            if (!remove(_to_subscribe, topic)) {
                _to_unsubscribe.emplace_back(topic);
            }
            flush_soon();
        }
    }

    void StreamConnection::resubscribe(const std::string_view topic) {
        if (_state != State::Ready || !_topics.contains(topic) || std::ranges::contains(_to_subscribe, topic)) {
            return;
        }
        // Unsubscribes go out before subscribes.
        if (!std::ranges::contains(_to_unsubscribe, topic)) {
            _to_unsubscribe.emplace_back(topic);
        }
        _to_subscribe.emplace_back(topic);
        flush_soon();
    }

    void StreamConnection::refused(const std::string_view request_id) {
        const auto request = std::ranges::find(_requests, request_id, &Request::id);
        if (_state != State::Ready || request == _requests.end()) {
            return;
        }
        std::vector<std::string> topics = std::move(request->topics);
        _requests.erase(request);
        if (topics.size() > 1) {
            // Which of them the venue has not is yet to be found.
            for (const std::string& topic: topics) {
                if (_topics.contains(topic)) {
                    send_subscribe(std::span<const std::string>(&topic, 1));
                }
            }
            return;
        }
        const std::string& topic = topics.front();
        const auto subscribed = _topics.find(topic);
        if (subscribed == _topics.end()) {
            return; // unsubscribed from meanwhile
        }
        _topics.erase(subscribed);
        remove(_to_subscribe, topic);
        remove(_to_unsubscribe, topic);
        if (_callbacks.on_refused) {
            _callbacks.on_refused(topic);
        }
    }

    void StreamConnection::logged_in() {
        if (_state == State::LoggingIn) {
            become_ready();
        }
    }

    void StreamConnection::reconnect() {
        // Its on_close finds the connection still started, so reconnects.
        if (_client && (_state == State::LoggingIn || _state == State::Ready)) {
            _client->close();
        }
    }

    void StreamConnection::send(const std::string_view frame) const {
        if (_state == State::Ready && _client) {
            _client->send(frame);
        }
    }

    void StreamConnection::connect() {
        if (!_source) {
            return connect_to(_endpoint);
        }
        _state = State::FindingEndpoint;
        const std::uint64_t lookup = ++_lookup;
        _source([this, lookup, alive = std::weak_ptr(_alive)](std::optional<ws::WSEndpoint> endpoint) {
            if (alive.expired() || lookup != _lookup || _state != State::FindingEndpoint) {
                return; // destroyed, stopped or started again meanwhile
            }
            on_endpoint(std::move(endpoint));
        });
    }

    void StreamConnection::on_endpoint(std::optional<ws::WSEndpoint> endpoint) {
        if (endpoint) {
            _endpoint = std::move(*endpoint);
            return connect_to(_endpoint);
        }
        // Tried again as a failed connection is, from the loop rather than from inside the
        // source's call, which may be inside connect().
        _state = State::WaitingToReconnect;
        _reconnect = _context.after(_backoff.next(), [this] { connect(); });
    }

    void StreamConnection::connect_to(const ws::WSEndpoint& endpoint) {
        _state = State::Connecting;
        auto client = ws::WSClient::connect(_context, endpoint, {
            .on_open = [this](ws::WSConnection) { on_open(); },
            .on_message = [this](ws::WSConnection, const std::string_view frame) {
                if (_callbacks.on_message) {
                    _callbacks.on_message(frame);
                }
            },
            .on_close = [this](const ws::WSCloseInfo& info) { on_close(info); },
        }, _options.ws);
        if (!client) {
            // TLS could not be set up; tried again like any failed connection, from the loop
            // rather than from inside start().
            const ws::WSCloseInfo info{.error = client.error(), .stage = ws::WSStage::resolve};
            _state = State::WaitingToReconnect;
            _reconnect = _context.after(std::chrono::milliseconds(0), [this, info] { reconnect_after(info); });
            return;
        }
        _client.emplace(std::move(*client));
    }

    void StreamConnection::on_open() {
        _opened_at = std::chrono::steady_clock::now();
        ping_later();
        if (_protocol.login) {
            _state = State::LoggingIn;
            _client->send(_protocol.login());
            return;
        }
        become_ready();
    }

    void StreamConnection::become_ready() {
        _state = State::Ready;
        // Everything again, on the new connection; sorted, so that the frames are repeatable.
        _to_unsubscribe.clear();
        _to_subscribe.clear();
        _to_subscribe.reserve(_topics.size());
        for (const auto& [topic, count]: _topics) {
            _to_subscribe.emplace_back(topic);
        }
        std::ranges::sort(_to_subscribe);
        flush();
        if (_callbacks.on_connected) {
            _callbacks.on_connected();
        }
    }

    void StreamConnection::on_close(const ws::WSCloseInfo& info) {
        // Let go of the client, which is safe from inside its own callback.
        _client.reset();
        _ping.cancel();
        _flush.cancel();
        _to_subscribe.clear();
        _to_unsubscribe.clear();
        _requests.clear();
        if (_state == State::Stopped) {
            return; // closed by stop()
        }
        const bool was_open = _state == State::LoggingIn || _state == State::Ready;
        if (was_open && std::chrono::steady_clock::now() - _opened_at >= _options.stable_after) {
            _backoff.reset();
        }
        reconnect_after(info);
    }

    void StreamConnection::reconnect_after(const ws::WSCloseInfo& info) {
        _state = State::WaitingToReconnect;
        const auto delay = _backoff.next();
        _reconnect = _context.after(delay, [this] { connect(); });
        if (_callbacks.on_disconnected) {
            _callbacks.on_disconnected(info, delay);
        }
    }

    void StreamConnection::ping_later() {
        if (_protocol.ping.empty()) {
            return;
        }
        _ping = _context.after(_protocol.ping_interval, [this] {
            if (_client) {
                _client->send(_protocol.ping);
                ping_later();
            }
        });
    }

    void StreamConnection::flush_soon() {
        if (!_flush.pending()) {
            _flush = _context.after(std::chrono::milliseconds(0), [this] { flush(); });
        }
    }

    void StreamConnection::flush() {
        _flush.cancel();
        if (_state != State::Ready || !_client) {
            return;
        }
        // Nothing, for a protocol without such a frame.
        if (_protocol.unsubscribe) {
            for_batches(_to_unsubscribe, _protocol.max_topics_per_frame, [&](const std::span<const std::string> part) { _client->send(_protocol.unsubscribe(part, {})); });
        }
        if (_protocol.subscribe) {
            for_batches(_to_subscribe, _protocol.max_topics_per_frame, [&](const std::span<const std::string> part) { send_subscribe(part); });
        }
        _to_unsubscribe.clear();
        _to_subscribe.clear();
    }

    void StreamConnection::send_subscribe(const std::span<const std::string> topics) {
        if (!_protocol.subscribe || !_client) {
            return;
        }
        std::string id = std::to_string(_next_request++);
        _client->send(_protocol.subscribe(topics, id));
        _requests.push_back(Request{.id = std::move(id), .topics = {topics.begin(), topics.end()}});
        if (_requests.size() > MAX_REQUESTS) {
            _requests.pop_front();
        }
    }
}
