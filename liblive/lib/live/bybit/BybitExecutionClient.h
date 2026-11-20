#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "adapter/bybit/feed/PrivateFeed.h"
#include "adapter/bybit/protocol/parser/RestParser.h"
#include "adapter/common/rest/RestFetch.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "live/bybit/ExecutionClientConfig.h"
#include "live/bybit/QueryError.h"
#include "live/execution/RestExecutionClient.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instruments.h"

namespace scoof::live::bybit {
    // The engine's client of Bybit's trading, its id and venue "BYBIT": it places, amends and
    // cancels orders by Bybit's V5 REST API, signed, and passes the engine what becomes of them
    // from a PrivateFeed, which it runs between start() and stop(); see RestExecutionClient.
    //
    // - Stops of linear and inverse contracts are Bybit's conditional orders, which the
    //   "order" topic tells triggered. An order Bybit could not take as it is, such as a stop on
    //   spot or an option's, is rejected without being sent.
    // - On each login it syncs the account, as the private stream sends neither the positions
    //   nor the open orders, and nothing of what happened while it was down: it fetches the
    //   positions, for the engine to seed its own from, and the open orders, of the categories
    //   and settle coins of the instruments loaded; those it did not place are adopted by the
    //   tracker, and canceled if ExecutionClientConfig::cancel_foreign_orders. Its own orders no
    //   longer open are looked up, with their fills. It is ready() once a sync has succeeded; a
    //   failed one is tried again.
    // - A submit whose outcome is unknown is looked up, see ExecutionClientConfig::look_up_delays.
    // - Positions are in one-way mode.
    //
    // Load the instruments first, with an InstrumentLoader or a MarketFeed of the same registry:
    // a sync waits for some to be loaded, and a LiveNode starts the execution clients once the
    // data clients have loaded theirs.
    //
    // Not thread-safe: use it on the loop's thread, as the engine is.
    class BybitExecutionClient final: public RestExecutionClient {
    public:
        // `send` sends to the REST host of the config's environment, see rest_host() and
        // send_with(). The registries must outlive it: `currencies` have the precisions of the
        // balances.
        BybitExecutionClient(const io::IOContext& context, adapter::RestSend send, const Instruments& instruments, const Currencies& currencies,
                             ExecutionClientConfig config, ExecutionClientCallbacks callbacks = {});

        // Starts the private feed: the orders' events come from it.
        void start() override;
        void stop() override;

        // Logged in, and the account synced since.
        [[nodiscard]]
        bool ready() const noexcept override {
            return _feed.connected() && _synced;
        }

        void submit(const Order& order) override;
        void modify(const Order& order, const ModifyOrder& command) override;
        void cancel(const Order& order) override;

        [[nodiscard]]
        const adapter::bybit::PrivateFeed& feed() const noexcept {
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
        struct LookUpRun;

        // What reads a page of an answer: the next page's cursor, empty after the last, or why
        // there is none to go by.
        using ReadPage = std::function<std::expected<std::string, QueryError>(const https::HttpsResponse& response)>;
        using PagesDone = std::move_only_function<void(std::optional<std::string> error)>;

        // A POST of `body` to `path`, and a GET of `target`, signed.
        [[nodiscard]]
        https::HttpsRequest post(std::string_view path, std::string body) const;
        [[nodiscard]]
        https::HttpsRequest get(std::string target) const;

        // GETs `target` of each cursor, from `cursor` on, reading each page with `read`, then
        // calls `done`, with why not if a page could not be had.
        void get_pages(std::function<std::string(std::string_view cursor)> target, ReadPage read, PagesDone done, std::string cursor = {});

        void sync();
        void part_synced(const std::shared_ptr<SyncRun>& run, std::optional<std::string> error);
        void finish_sync(const std::shared_ptr<SyncRun>& run);
        void sync_failed(std::string_view reason);

        void look_up_in(const std::shared_ptr<LookUpRun>& run, bool history);
        void found(const std::shared_ptr<LookUpRun>& run, scoof::bybit::Order order);

        const Instruments& _instruments;
        ExecutionClientConfig _config;
        std::function<void(const AccountSync& sync)> _on_synced;
        std::function<void(std::string_view reason)> _on_sync_failed;
        scoof::bybit::RestParser _parser;
        bool _synced = false;
        std::uint64_t _sync_generation = 0; // of the latest sync; the answers to older ones are dropped
        io::Timer _sync_retry;
        adapter::bybit::PrivateFeed _feed;
    };
}
