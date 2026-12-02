#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "adapter/binance/execution/ExecutionTracker.h"
#include "adapter/binance/feed/PrivateFeedConfig.h"
#include "adapter/binance/protocol/msg/AccountUpdate.h"
#include "adapter/binance/protocol/parser/RestParser.h"
#include "adapter/binance/protocol/parser/WSParser.h"
#include "adapter/common/feed/PrivateFeedCallbacks.h"
#include "adapter/common/feed/PrivateFeedStats.h"
#include "adapter/common/rest/RestFetch.h"
#include "adapter/common/stream/StreamConnection.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instruments.h"

namespace scoof::adapter::binance {
    // What PrivateFeed hands on, on the loop's thread: balances as Binance's ACCOUNT_UPDATE has
    // them, with the positions that changed beside them and why.
    using PrivateFeedCallbacks = adapter::PrivateFeedCallbacks<scoof::binance::AccountUpdate>;

    // Binance's user data stream, of the futures account behind an API key: its orders, their
    // fills and its positions as the model's order events and position snapshots, through an
    // ExecutionTracker, and its balances. Funding comes on it only as a change of the balance,
    // so the owner asks for it by REST (GET /fapi/v1/income) and gives it to the tracker.
    //
    // The stream is addressed by a listen key, which it asks the REST API for, through `send`,
    // before every connection: Binance hands out the one already active, if there is one, so a
    // connection lost picks up the same stream. It keeps the key alive every
    // PrivateFeedConfig::keepalive while connected, and connects anew, with a new key, when
    // Binance says it expired. There is no login on the stream itself: being connected is being
    // logged in, which on_logged_in says.
    //
    // The tracker converts only what is of the instruments loaded into `instruments`: load them
    // first, with an InstrumentLoader, or a MarketFeed of the same registry; it counts the rest
    // skipped. Track the orders made here with tracker().track() before they are sent. Seed the
    // positions from the REST API, too: fills only move a position from what it was.
    //
    // A key Binance refuses stops the feed, as it would be refused again: on_login_failed says
    // why, and start() tries again. A listen key it could not get for any other reason is asked
    // for again after the stream's backoff.
    //
    // Not thread-safe: use it on the loop's thread, or while no thread runs the loop.
    class PrivateFeed final {
    public:
        using Callbacks = PrivateFeedCallbacks;

        // The registries must outlive it: `currencies` have the precisions of the balances.
        // `send` reaches the REST host of the config's environment.
        PrivateFeed(const io::IOContext& context, RestSend send, const Instruments& instruments, const Currencies& currencies, PrivateFeedConfig config,
                    PrivateFeedCallbacks callbacks);

        PrivateFeed(const PrivateFeed&) = delete;
        PrivateFeed& operator=(const PrivateFeed&) = delete;

        // Connects, with a listen key, and keeps doing so until stop().
        void start();
        // Closes the stream; start() connects again. The listen key is left to expire, as
        // another connection of the same key, say a program's of the same account, may use it.
        void stop();

        // Connected to the user data stream.
        [[nodiscard]]
        bool connected() const noexcept {
            return _connection.connected();
        }

        // What it keeps of the orders and positions, from the pushes: the owner tracks the
        // orders it makes here, and reads what the tracker holds.
        [[nodiscard]]
        ExecutionTracker& tracker() noexcept {
            return _tracker;
        }

        [[nodiscard]]
        const ExecutionTracker& tracker() const noexcept {
            return _tracker;
        }

        [[nodiscard]]
        const PrivateFeedStats& stats() const noexcept {
            return _stats;
        }

    private:
        // Asks for the listen key, and hands its stream's endpoint to `done`.
        void find_endpoint(StreamConnection::EndpointHandler done);
        void keep_alive_later();
        void keep_alive();
        // Connects anew, for a new listen key.
        void renew();
        void on_message(std::string_view frame);
        void on_account(const scoof::binance::AccountUpdate& update, LocalTime ts_local);
        void deliver(const std::vector<OrderEvent>& events);

        const io::IOContext& _context;
        RestSend _send;
        PrivateFeedConfig _config;
        PrivateFeedCallbacks _callbacks;
        PrivateFeedStats _stats;
        ExecutionTracker _tracker;
        scoof::binance::WSParser _parser;
        scoof::binance::RestParser _rest_parser;
        // The key of the stream connected to, or being connected to.
        std::string _listen_key;
        // Held weakly by the REST requests' handlers, which find the feed gone when it is.
        std::shared_ptr<char> _alive = std::make_shared<char>();
        io::Timer _keepalive;
        StreamConnection _connection; // last: its callbacks use the rest
    };
}
