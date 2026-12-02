#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "adapter/common/details/StringHash.h"
#include "adapter/common/stream/Backoff.h"
#include "adapter/common/stream/StreamCallbacks.h"
#include "adapter/common/stream/StreamOptions.h"
#include "adapter/common/stream/StreamProtocol.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "connect/ws/WSClient.h"
#include "connect/ws/WSEndpoint.h"

namespace scoof::adapter {
    // One stream of a venue, kept connected: it reconnects whenever the connection ends, with
    // delays from Backoff, pings it while it is open, and keeps its subscriptions, which it
    // subscribes to again on every connection.
    //
    // Subscriptions are counted per topic: the first subscribe() of a topic subscribes to it and
    // its last unsubscribe() unsubscribes. Changes made in one turn of the loop go out together,
    // in as few frames as the protocol allows.
    //
    // A topic the venue does not have is dropped, once the owner, reading the venue's answer,
    // says so with refused(): some venues refuse a whole frame for one such topic, so the
    // others of its frame are subscribed to again, a frame each.
    //
    // Its endpoint is given, or found anew before each connection by an EndpointSource, for a
    // stream addressed by something that changes, as Binance's private stream is by a listen key
    // its REST API hands out.
    //
    // Use it on the loop's thread, or while no thread runs the loop. Destroying it ends the
    // connection without calling back.
    class StreamConnection final {
    public:
        // Given the endpoint to connect to, or nothing when there is none for now; called once.
        using EndpointHandler = std::move_only_function<void(std::optional<ws::WSEndpoint>)>;
        // Finds the endpoint of the next connection, calling `done` on the loop's thread, from
        // inside the call or later. Nothing found counts as a connection that failed: it is tried
        // again after the backoff's delay, but not told to on_disconnected, as the source knows
        // why, and tells its owner itself. A `done` called once the connection is stopped,
        // started again or destroyed does nothing.
        using EndpointSource = std::function<void(EndpointHandler done)>;

        StreamConnection(const io::IOContext& context, ws::WSEndpoint endpoint, StreamProtocol protocol, StreamCallbacks callbacks, StreamOptions options = {});
        StreamConnection(const io::IOContext& context, EndpointSource source, StreamProtocol protocol, StreamCallbacks callbacks, StreamOptions options = {});
        ~StreamConnection();

        StreamConnection(const StreamConnection&) = delete;
        StreamConnection& operator=(const StreamConnection&) = delete;

        // Connects, and keeps connecting until stop().
        void start();

        // Closes the connection and stops reconnecting; start() connects again.
        void stop();

        // Closes the connection, which reconnects as after any other close, telling
        // on_disconnected: for a venue's message saying the connection is of no more use, as
        // Binance's that its listen key expired. Nothing while not connected.
        void reconnect();

        void subscribe(std::string_view topic);
        void unsubscribe(std::string_view topic);

        // Unsubscribes from `topic`, subscribed to, and subscribes again, keeping its count: for
        // a new snapshot of data kept from its pushes, found out of sync. Nothing while not
        // connected, as connecting subscribes anew, or while its subscribe is yet to go out.
        void resubscribe(std::string_view topic);

        // The venue refused the subscribe request `request_id`, as it has not one of its topics.
        // Of a request of several topics, each still subscribed to is asked for again, in a
        // request of its own, which tells which one the venue does not have; a topic refused on
        // its own is dropped, as if unsubscribed from as often as subscribed to, and
        // on_refused named. Ids of an earlier connection, or of long ago, are ignored.
        void refused(std::string_view request_id);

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
            FindingEndpoint,
            Connecting,
            LoggingIn,
            Ready,
            WaitingToReconnect,
        };

        void connect();
        void connect_to(const ws::WSEndpoint& endpoint);
        void on_endpoint(std::optional<ws::WSEndpoint> endpoint);
        void on_open();
        void on_close(const ws::WSCloseInfo& info);
        void reconnect_after(const ws::WSCloseInfo& info);
        void become_ready();
        void ping_later();
        void flush_soon();
        void flush();
        void send_subscribe(std::span<const std::string> topics);

        // A subscribe request sent on this connection, kept for refused().
        struct Request final {
            std::string id;
            std::vector<std::string> topics;
        };
        // The most requests kept: a venue answers a request at once.
        static constexpr std::size_t MAX_REQUESTS = 256;

        const io::IOContext& _context;
        ws::WSEndpoint _endpoint;
        EndpointSource _source; // empty for the given _endpoint
        // Which lookup of the source an answer is to, so that one stopped, or of a connection
        // before, is ignored; and the token its handler holds weakly, so that it finds the
        // connection gone.
        std::uint64_t _lookup = 0;
        std::shared_ptr<char> _alive = std::make_shared<char>();
        StreamProtocol _protocol;
        StreamCallbacks _callbacks;
        StreamOptions _options;
        Backoff _backoff;

        State _state{State::Stopped};
        std::optional<ws::WSClient> _client;
        std::chrono::steady_clock::time_point _opened_at{};

        // Subscriptions per topic, and what changed while Ready that is yet to go out.
        details::StringMap<std::size_t> _topics;
        std::vector<std::string> _to_subscribe;
        std::vector<std::string> _to_unsubscribe;
        // The latest subscribe requests, oldest first, and the id of the next.
        std::deque<Request> _requests;
        std::uint64_t _next_request = 1;

        io::Timer _ping;
        io::Timer _reconnect;
        io::Timer _flush;
    };
}
