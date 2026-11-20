#pragma once

#include <string>
#include <string_view>

#include "adapter/bybit/execution/ExecutionTracker.h"
#include "adapter/bybit/feed/PrivateFeedConfig.h"
#include "adapter/bybit/protocol/OpResponse.h"
#include "adapter/bybit/protocol/msg/Wallet.h"
#include "adapter/bybit/protocol/parser/WSParser.h"
#include "adapter/common/feed/PrivateFeedCallbacks.h"
#include "adapter/common/feed/PrivateFeedStats.h"
#include "adapter/common/stream/StreamConnection.h"
#include "connect/io/IOContext.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instruments.h"

namespace scoof::adapter::bybit {
    // What PrivateFeed hands on, on the loop's thread: balances as Bybit's wallets.
    using PrivateFeedCallbacks = adapter::PrivateFeedCallbacks<scoof::bybit::Wallet>;

    // Bybit's private stream, of the account behind an API key: its orders, their fills, its
    // positions and the funding they pay as the model's order events, position snapshots and
    // funding payments, through an ExecutionTracker,
    // and its wallets as Bybit sends them. It logs in on every connection, then subscribes to
    // PrivateFeedConfig::topics, and reconnects by itself, as a MarketFeed's streams do.
    //
    // The tracker converts only what is of the instruments loaded into `instruments`: load them
    // first, with an InstrumentLoader, or a MarketFeed of the same registry; it counts the rest
    // skipped. Track the orders made here with tracker().track() before they are sent. Seed the
    // positions from the REST API, too: fills only move a position from what it was.
    //
    // A refused login stops the feed, as the same key would be refused again: on_login_failed
    // says why, and start() tries again.
    //
    // Not thread-safe: use it on the loop's thread, or while no thread runs the loop.
    class PrivateFeed final {
    public:
        using Callbacks = PrivateFeedCallbacks;

        // The registries must outlive it: `currencies` have the precisions of the balances.
        PrivateFeed(const io::IOContext& context, const Instruments& instruments, const Currencies& currencies, PrivateFeedConfig config,
                    PrivateFeedCallbacks callbacks);

        PrivateFeed(const PrivateFeed&) = delete;
        PrivateFeed& operator=(const PrivateFeed&) = delete;

        // Connects, logs in and subscribes, and keeps doing so until stop().
        void start();
        // Closes the stream; start() connects again.
        void stop();

        // Logged in, and the subscriptions sent.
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
        [[nodiscard]]
        std::string login() const;
        void on_message(std::string_view frame);
        void on_answer(const scoof::bybit::OpResponse& answer);
        void deliver(const std::vector<OrderEvent>& events);

        PrivateFeedConfig _config;
        PrivateFeedCallbacks _callbacks;
        PrivateFeedStats _stats;
        ExecutionTracker _tracker;
        scoof::bybit::WSParser _parser;
        StreamConnection _connection; // last: its callbacks use the rest
    };
}
