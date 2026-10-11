#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "adapter/common/feed/PrivateFeedCallbacks.h"
#include "adapter/common/feed/PrivateFeedStats.h"
#include "adapter/common/stream/StreamConnection.h"
#include "adapter/okx/execution/ExecutionTracker.h"
#include "adapter/okx/feed/PrivateFeedConfig.h"
#include "adapter/okx/instrument/ContractSizes.h"
#include "io/IOContext.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instruments.h"
#include "protocol/okx/msg/Account.h"
#include "protocol/okx/msg/Event.h"
#include "protocol/okx/parser/WSParser.h"

namespace scoof::adapter::okx {
    // What PrivateFeed hands on, on the loop's thread: balances as OKX's accounts.
    using PrivateFeedCallbacks = adapter::PrivateFeedCallbacks<scoof::okx::Account>;

    // OKX's private stream, of the account behind an API key: its orders, with their fills, and
    // its positions as the model's order events and position snapshots, through an
    // ExecutionTracker, and its balances as OKX sends them. It logs in on every connection, then
    // subscribes to PrivateFeedConfig::channels, and reconnects by itself, as a MarketFeed's
    // streams do. Sizes of linear contracts are in the base currency, see ContractSizes.
    //
    // The tracker converts only what is of the instruments loaded into the registries: load
    // them first, with an InstrumentLoader, or a MarketFeed of the same ones; it counts the rest
    // skipped. Track the orders made here with tracker().track() before they are sent. OKX
    // pushes the open positions on subscribing, which seeds the tracker's.
    //
    // A refused login stops the feed, as the same key would be refused again: on_login_failed
    // says why, and start() tries again.
    //
    // Not thread-safe: use it on the loop's thread, or while no thread runs the loop.
    class PrivateFeed final {
    public:
        using Callbacks = PrivateFeedCallbacks;

        // The registries must outlive it.
        PrivateFeed(const io::IOContext& context, const Instruments& instruments, const Currencies& currencies, const ContractSizes& contract_sizes,
                    PrivateFeedConfig config, PrivateFeedCallbacks callbacks);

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
        // orders it makes here, and applies the rejections OKX answers requests with.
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
        std::string login();
        void on_message(std::string_view frame);
        void on_event(const scoof::okx::Event& event);
        void login_failed(std::string_view reason);
        void deliver(const std::vector<OrderEvent>& events);

        PrivateFeedConfig _config;
        PrivateFeedCallbacks _callbacks;
        PrivateFeedStats _stats;
        ExecutionTracker _tracker;
        scoof::okx::WSParser _parser;
        // A login went out on this connection, and OKX has yet to answer it: OKX answers a
        // refused one with an "error" event, not a "login" one.
        bool _awaiting_login = false;
        StreamConnection _connection; // last: its callbacks use the rest
    };
}
