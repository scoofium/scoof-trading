#pragma once

#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "common/RestFetch.h"
#include "domain/Currencies.h"
#include "execution/ExecutionEngine.h"
#include "https/HttpsResult.h"
#include "instrument/Instruments.h"
#include "io/IOContext.h"
#include "okx/ContractSizes.h"
#include "okx/ExecutionClientConfig.h"
#include "okx/PrivateFeed.h"
#include "okx/parser/RestParser.h"

namespace scoof::adapter::okx {
    // The engine's client of OKX's trading, its id and venue "OKX": it places, amends and
    // cancels orders by OKX's REST API, signed, and passes the engine what becomes of them from
    // a PrivateFeed, which it runs between start() and stop().
    //
    // - An order is tracked by the feed's tracker before it is sent, so that its pushes are
    //   known for its own. OKX's answer to placing it accepts it, or rejects it saying why;
    //   the pushes of channel "orders" then fill, amend and cancel it. An answer and a push
    //   that say the same are passed on once.
    // - An order OKX could not take as it is, such as a stop order or a size that is no exact
    //   number of contracts, is rejected without being sent.
    // - A modify or cancel OKX refuses leaves the order as it was, which on_request_failed
    //   tells. So does a request whose answer was lost: a POST is never sent twice, as OKX may
    //   have placed the order, and the order stays submitted until the pushes tell.
    // - Positions are OKX's, from channel "positions". The engine seeds its own from them, and
    //   checks them against its fills.
    //
    // Sizes of linear contracts are in the base currency, see ContractSizes; load the
    // instruments first, with an InstrumentLoader or a MarketFeed of the same registries.
    //
    // Not thread-safe: use it on the loop's thread, as the engine is.
    class OkxExecutionClient final: public ExecutionClient {
    public:
        // `send` sends to OKX's REST host, see send_with(). The registries must outlive it.
        OkxExecutionClient(const io::IOContext& context, RestSend send, const Instruments& instruments, const Currencies& currencies,
                           const ContractSizes& contract_sizes, ExecutionClientConfig config, ExecutionClientCallbacks callbacks = {});

        // Starts the private feed: the orders' events come from it.
        void start() override;
        void stop() override;
        // Forgets the orders that are closed, and the counters; OKX keeps the open orders.
        void reset() override;

        // Forgets the orders that are closed, which are kept to tell repeated pushes; how many.
        // For a client that runs long, now and then.
        std::size_t forget_closed();

        void submit(const Order& order) override;
        void modify(const Order& order, const ModifyOrder& command) override;
        void cancel(const Order& order) override;

        [[nodiscard]]
        const PrivateFeed& feed() const noexcept {
            return _feed;
        }

        [[nodiscard]]
        const ExecutionClientStats& stats() const noexcept {
            return _stats;
        }

    private:
        // What an answer to a request came to.
        struct Answer final {
            enum class Outcome: std::uint8_t {
                taken,
                refused,
                unknown,
            };

            Outcome outcome = Outcome::unknown;
            std::string reason{};
            std::string ord_id{};
            std::optional<std::chrono::milliseconds> ts{};
        };

        void post(std::string_view path, std::string body, const ClientOrderId& id, OrderRequest request);
        void on_answer(const ClientOrderId& id, OrderRequest request, const https::HttpsResult& result);
        [[nodiscard]]
        Answer read(const https::HttpsResult& result);

        // Rejects the order `id`: in the tracker too if it was `tracked` for this submit.
        void reject(const ClientOrderId& id, std::string reason, bool tracked);
        void failed(const ClientOrderId& id, OrderRequest request, std::string reason, bool outcome_unknown);
        // Applies `event`, of a REST answer, to the tracker, and passes it on unless a push did.
        void apply(const OrderEvent& event);
        void deliver(const OrderEvent& event);
        void deliver(const PositionSnapshot& snapshot);

        [[nodiscard]]
        std::chrono::milliseconds now() const;

        RestSend _send;
        const Instruments& _instruments;
        const ContractSizes& _sizes;
        ExecutionClientConfig _config;
        ExecutionClientCallbacks _callbacks;
        ExecutionClientStats _stats;
        scoof::okx::RestParser _parser;
        PrivateFeed _feed;
        // Lets the answers to requests in flight find the client, unless it is gone.
        std::shared_ptr<OkxExecutionClient*> _self;
    };
}
