#pragma once

#include "bybit/ExecutionClientConfig.h"
#include "bybit/PrivateFeed.h"
#include "bybit/parser/RestParser.h"
#include "common/RestExecutionClient.h"
#include "common/RestFetch.h"
#include "instrument/Instruments.h"
#include "io/IOContext.h"

namespace scoof::adapter::bybit {
    // The engine's client of Bybit's trading, its id and venue "BYBIT": it places, amends and
    // cancels orders by Bybit's V5 REST API, signed, and passes the engine what becomes of them
    // from a PrivateFeed, which it runs between start() and stop(); see RestExecutionClient.
    //
    // - Stops of linear and inverse contracts are Bybit's conditional orders, which the
    //   "order" topic tells triggered. An order Bybit could not take as it is, such as a stop on
    //   spot or an option's, is rejected without being sent.
    // - Positions are Bybit's, from topic "position", in one-way mode. The engine seeds its own
    //   from them, and checks them against its fills.
    //
    // Load the instruments first, with an InstrumentLoader or a MarketFeed of the same registry.
    //
    // Not thread-safe: use it on the loop's thread, as the engine is.
    class BybitExecutionClient final: public RestExecutionClient {
    public:
        // `send` sends to the REST host of the config's environment, see rest_host() and
        // send_with().
        // `instruments` must outlive it.
        BybitExecutionClient(const io::IOContext& context, RestSend send, const Instruments& instruments, ExecutionClientConfig config,
                             ExecutionClientCallbacks callbacks = {});

        // Starts the private feed: the orders' events come from it.
        void start() override;
        void stop() override;

        void submit(const Order& order) override;
        void modify(const Order& order, const ModifyOrder& command) override;
        void cancel(const Order& order) override;

        [[nodiscard]]
        const PrivateFeed& feed() const noexcept {
            return _feed;
        }

    protected:
        [[nodiscard]]
        ExecutionTrackerBase& tracker() noexcept override {
            return _feed.tracker();
        }

        [[nodiscard]]
        RequestAnswer read_answer(const https::HttpsResponse& response, OrderRequest request) override;

    private:
        // A POST of `body` to `path`, signed.
        [[nodiscard]]
        https::HttpsRequest post(std::string_view path, std::string body) const;

        const Instruments& _instruments;
        ExecutionClientConfig _config;
        scoof::bybit::RestParser _parser;
        PrivateFeed _feed;
    };
}
