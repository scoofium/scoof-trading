#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "adapter/binance/feed/PrivateFeed.h"
#include "adapter/binance/protocol/msg/Income.h"
#include "adapter/binance/protocol/msg/Order.h"
#include "adapter/binance/protocol/parser/RestParser.h"
#include "adapter/common/rest/RestFetch.h"
#include "connect/https/message/HttpMethod.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "live/binance/ExecutionClientConfig.h"
#include "live/execution/RestExecutionClient.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instruments.h"

namespace scoof::live::binance {
    // The engine's client of Binance's USDⓈ-M futures trading, its id and venue "BINANCE": it
    // places, modifies and cancels orders by the REST API, signed, and passes the engine what
    // becomes of them from a PrivateFeed, which it runs between start() and stop(); see
    // RestExecutionClient.
    //
    // - Stops are Binance's STOP and STOP_MARKET orders, which the stream tells triggered.
    //   Binance modifies only limit orders: a modify of another is refused without being sent.
    // - On each login it syncs the account, as the stream sends nothing of what happened while
    //   it was down: it checks the account is in one-way mode, the only one the model keeps,
    //   failing the sync if not; fetches the positions, for the engine to seed its own from or
    //   check them against, one the tracker holds and Binance no longer lists reported flat; the
    //   balances; and the open
    //   orders, those it did not place adopted by the tracker, and canceled if
    //   ExecutionClientConfig::cancel_foreign_orders. Its own orders no longer open are looked
    //   up, with their fills. It is ready() once a sync has succeeded; a failed one is tried
    //   again.
    // - A submit whose outcome is unknown is looked up, see ExecutionClientConfig::look_up_delays.
    // - Funding, which the stream tells only as a change of the balance, comes from the
    //   account's income, asked for every ExecutionClientConfig::funding_poll from the first
    //   login on: what was paid before it is not asked for.
    //
    // Load the instruments first, with an InstrumentLoader or a MarketFeed of the same registry:
    // a sync waits for some to be loaded, and a LiveNode starts the execution clients once the
    // data clients have loaded theirs.
    //
    // Not thread-safe: use it on the loop's thread, as the engine is.
    class BinanceExecutionClient final: public RestExecutionClient {
    public:
        // `send` sends to the REST host of the config's environment, see rest_host() and
        // send_with(). The registries must outlive it: `currencies` have the precisions of the
        // balances.
        BinanceExecutionClient(const io::IOContext& context, adapter::RestSend send, const Instruments& instruments, const Currencies& currencies,
                               ExecutionClientConfig config, ExecutionClientCallbacks callbacks = {});

        // Starts the private feed: the orders' events come from it.
        void start() override;
        void stop() override;

        // Connected, and the account synced since.
        [[nodiscard]]
        bool ready() const noexcept override {
            return _feed.connected() && _synced;
        }

        void submit(const Order& order) override;
        void modify(const Order& order, const ModifyOrder& command) override;
        void cancel(const Order& order) override;

        [[nodiscard]]
        const adapter::binance::PrivateFeed& feed() const noexcept {
            return _feed;
        }

    protected:
        [[nodiscard]]
        adapter::ExecutionTrackerBase& tracker() noexcept override {
            return _feed.tracker();
        }

        [[nodiscard]]
        RequestAnswer read_answer(const https::HttpsResponse& response, OrderRequest request) override;

        void look_up(const Order& order, LookUpDone done) override;

    private:
        struct SyncRun;

        // A request of `method` to `path`, with `query`, signed now.
        [[nodiscard]]
        https::HttpsRequest signed_by_key(https::HttpMethod method, std::string_view path, std::string_view query = {}) const;

        void sync();
        void part_synced(const std::shared_ptr<SyncRun>& run, std::optional<std::string> error);
        void finish_sync(const std::shared_ptr<SyncRun>& run);
        void sync_failed(std::string_view reason);

        // Gives the order looked up its fills, then itself: a close waits for the fills Binance
        // counts.
        void found(scoof::binance::Order order, LookUpDone done);

        // Asks for the funding after the next poll's delay, unless that is under way or the
        // feed is down.
        void schedule_funding();
        // Asks for the funding from _funding_since on, a page at a time.
        void poll_funding();
        // Applies those of `incomes` not applied yet; whether there may be more after them.
        [[nodiscard]]
        bool apply_funding(const std::vector<scoof::binance::Income>& incomes);

        const Instruments& _instruments;
        ExecutionClientConfig _config;
        std::function<void(const AccountSync& sync)> _on_synced;
        std::function<void(std::string_view reason)> _on_sync_failed;
        scoof::binance::RestParser _parser;
        bool _synced = false;
        std::uint64_t _sync_generation = 0; // of the latest sync; the answers to older ones are dropped
        io::Timer _sync_retry;
        // The funding: that from _funding_since on is asked for, and the entries of that time
        // applied already, by their ids, kept to tell them when they come again.
        std::optional<std::chrono::milliseconds> _funding_since;
        std::unordered_set<std::uint64_t> _funding_applied;
        bool _funding_polling = false;
        io::Timer _funding_timer;
        adapter::binance::PrivateFeed _feed;
    };
}
