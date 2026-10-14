#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "adapter/common/rest/RestFetch.h"
#include "adapter/okx/feed/PrivateFeed.h"
#include "adapter/okx/instrument/ContractSizes.h"
#include "io/IOContext.h"
#include "io/Timer.h"
#include "live/execution/RestExecutionClient.h"
#include "live/okx/ExecutionClientConfig.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instruments.h"
#include "protocol/okx/msg/Bill.h"
#include "protocol/okx/parser/RestParser.h"

namespace scoof::live::okx {
    // The engine's client of OKX's trading, its id and venue "OKX": it places, amends and
    // cancels orders by OKX's REST API, signed, and passes the engine what becomes of them from
    // a PrivateFeed, which it runs between start() and stop(); see RestExecutionClient.
    //
    // - An order OKX could not take as it is, such as a stop order, which is one of OKX's algo
    //   orders, or a size that is no exact number of contracts, is rejected without being sent.
    // - Positions are OKX's, from channel "positions". The engine seeds its own from them, and
    //   checks them against its fills.
    // - Funding, which OKX pushes no message of, comes from the account's funding bills, asked
    //   for every ExecutionClientConfig::funding_poll from the first login on: what was paid
    //   before the client started is not its positions'. Each bill is applied once.
    //
    // Sizes of linear contracts are in the base currency, see ContractSizes; load the
    // instruments first, with an InstrumentLoader or a MarketFeed of the same registries.
    //
    // Not thread-safe: use it on the loop's thread, as the engine is.
    class OkxExecutionClient final: public RestExecutionClient {
    public:
        // `send` sends to OKX's REST host, see send_with(). The registries must outlive it.
        OkxExecutionClient(const io::IOContext& context, adapter::RestSend send, const Instruments& instruments, const Currencies& currencies,
                           const adapter::okx::ContractSizes& contract_sizes, ExecutionClientConfig config, ExecutionClientCallbacks callbacks = {});

        // Starts the private feed: the orders' events come from it.
        void start() override;
        void stop() override;

        // Its private feed logged in. It does not sync the account: OKX sends the open
        // positions on subscribing, but not the open orders, which it leaves untold.
        [[nodiscard]]
        bool ready() const noexcept override {
            return _feed.connected();
        }

        void submit(const Order& order) override;
        void modify(const Order& order, const ModifyOrder& command) override;
        void cancel(const Order& order) override;

        [[nodiscard]]
        const adapter::okx::PrivateFeed& feed() const noexcept {
            return _feed;
        }

    protected:
        [[nodiscard]]
        adapter::ExecutionTrackerBase& tracker() noexcept override {
            return _feed.tracker();
        }

        [[nodiscard]]
        RequestAnswer read_answer(const https::HttpsResponse& response, OrderRequest request) override;

    private:
        // A POST of `body` to `path`, signed.
        [[nodiscard]]
        https::HttpsRequest post(std::string_view path, std::string body) const;

        // Asks for the funding bills after the next poll's delay, unless that is under way or
        // the private feed is not logged in.
        void schedule_funding();
        // Asks for the funding bills from _funding_since on, a page at a time: the page older
        // than the bill `after`, added to `bills`, the newer pages', newest first.
        void poll_funding(std::optional<std::string> after = std::nullopt, std::vector<scoof::okx::Bill> bills = {});
        // Applies `bills`, newest first as OKX gives them, oldest first, each once.
        void apply_funding(const std::vector<scoof::okx::Bill>& bills);

        const Instruments& _instruments;
        const adapter::okx::ContractSizes& _sizes;
        ExecutionClientConfig _config;
        scoof::okx::RestParser _parser;
        adapter::okx::PrivateFeed _feed;

        // The funding bills: those from _funding_since on are asked for, and those of that time
        // already applied are kept, by id, so that they are not applied again.
        std::optional<std::chrono::milliseconds> _funding_since;
        std::unordered_map<std::string, std::chrono::milliseconds> _funding_applied;
        bool _funding_polling = false;
        io::Timer _funding_timer;
    };
}
