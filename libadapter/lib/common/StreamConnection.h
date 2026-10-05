#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "common/Backoff.h"
#include "common/StreamCallbacks.h"
#include "common/StreamOptions.h"
#include "common/StreamProtocol.h"
#include "io/IOContext.h"
#include "io/Timer.h"
#include "ws/WSClient.h"
#include "ws/WSEndpoint.h"

namespace scoof::adapter {
    // One stream of a venue, kept connected: it reconnects whenever the connection ends, with
    // delays from Backoff, pings it while it is open, and keeps its subscriptions, which it
    // subscribes to again on every connection.
    //
    // Subscriptions are counted per topic: the first subscribe() of a topic subscribes to it and
    // its last unsubscribe() unsubscribes. Changes made in one turn of the loop go out together,
    // in as few frames as the protocol allows.
    //
    // Use it on the loop's thread, or while no thread runs the loop. Destroying it ends the
    // connection without calling back.
    class StreamConnection final {
    public:
        StreamConnection(const io::IOContext& context, ws::WSEndpoint endpoint, StreamProtocol protocol, StreamCallbacks callbacks, StreamOptions options = {});
        ~StreamConnection();

        StreamConnection(const StreamConnection&) = delete;
        StreamConnection& operator=(const StreamConnection&) = delete;

        // Connects, and keeps connecting until stop().
        void start();

        // Closes the connection and stops reconnecting; start() connects again.
        void stop();

        void subscribe(std::string_view topic);
        void unsubscribe(std::string_view topic);

        // The login the protocol sent succeeded: the subscriptions go out now.
        void logged_in();

        // Sends `frame` while connected; dropped otherwise.
        void send(std::string_view frame) const;

        // Open, and logged in when the protocol logs in.
        [[nodiscard]]
        bool connected() const noexcept {
            return _state == State::Ready;
        }

        // Topics subscribed to, whether or not connected.
        [[nodiscard]]
        std::size_t subscriptions() const noexcept {
            return _topics.size();
        }

        // Whether `topic` is subscribed to: as many subscribe() calls as unsubscribe() ones have not ended it.
        [[nodiscard]]
        bool subscribed(const std::string_view topic) const noexcept {
            return _topics.contains(topic);
        }

    private:
        enum class State: std::uint8_t {
            Stopped,
            Connecting,
            LoggingIn,
            Ready,
            WaitingToReconnect,
        };

        void connect();
        void on_open();
        void on_close(const ws::WSCloseInfo& info);
        void reconnect_after(const ws::WSCloseInfo& info);
        void become_ready();
        void ping_later();
        void flush_soon();
        void flush();
        void send_batches(const std::function<std::string(std::span<const std::string>)>& frame, std::vector<std::string>& topics) const;

        const io::IOContext& _context;
        ws::WSEndpoint _endpoint;
        StreamProtocol _protocol;
        StreamCallbacks _callbacks;
        StreamOptions _options;
        Backoff _backoff;

        State _state{State::Stopped};
        std::optional<ws::WSClient> _client;
        std::chrono::steady_clock::time_point _opened_at{};

        // Hashes topics by their text, so that a lookup by view builds no string.
        struct TopicHash final {
            using is_transparent = void;

            std::size_t operator()(const std::string_view topic) const noexcept {
                return std::hash<std::string_view>{}(topic);
            }
        };

        // Subscriptions per topic, and what changed while Ready that is yet to go out.
        std::unordered_map<std::string, std::size_t, TopicHash, std::equal_to<>> _topics;
        std::vector<std::string> _to_subscribe;
        std::vector<std::string> _to_unsubscribe;

        io::Timer _ping;
        io::Timer _reconnect;
        io::Timer _flush;
    };
}
