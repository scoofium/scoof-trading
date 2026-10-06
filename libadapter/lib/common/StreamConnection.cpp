#include "StreamConnection.h"

#include <algorithm>
#include <random>
#include <utility>

#include "ws/WSConnection.h"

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
    }

    StreamConnection::StreamConnection(const io::IOContext& context, ws::WSEndpoint endpoint, StreamProtocol protocol, StreamCallbacks callbacks, StreamOptions options):
        _context(context),
        _endpoint(std::move(endpoint)),
        _protocol(std::move(protocol)),
        _callbacks(std::move(callbacks)),
        _options(std::move(options)),
        _backoff(_options.backoff, _options.seed.value_or(std::random_device{}())) {}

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
        _ping.cancel();
        _reconnect.cancel();
        _flush.cancel();
        _to_subscribe.clear();
        _to_unsubscribe.clear();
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
        _topics.emplace(std::string(topic), 1);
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

    void StreamConnection::logged_in() {
        if (_state == State::LoggingIn) {
            become_ready();
        }
    }

    void StreamConnection::send(const std::string_view frame) const {
        if (_state == State::Ready && _client) {
            _client->send(frame);
        }
    }

    void StreamConnection::connect() {
        _state = State::Connecting;
        auto client = ws::WSClient::connect(_context, _endpoint, {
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
            _to_subscribe.push_back(topic);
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
        send_batches(_protocol.unsubscribe, _to_unsubscribe);
        send_batches(_protocol.subscribe, _to_subscribe);
    }

    void StreamConnection::send_batches(const std::function<std::string(std::span<const std::string>)>& frame, std::vector<std::string>& topics) const {
        if (!frame) {
            topics.clear(); // a protocol without such a frame
            return;
        }
        const std::size_t batch = std::max<std::size_t>(_protocol.max_topics_per_frame, 1);
        for (std::size_t first = 0; first < topics.size(); first += batch) {
            const std::span<const std::string> part(topics.data() + first, std::min(batch, topics.size() - first));
            _client->send(frame(part));
        }
        topics.clear();
    }
}
