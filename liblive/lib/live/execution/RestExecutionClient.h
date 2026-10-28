#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "adapter/common/Clock.h"
#include "adapter/common/execution/ExecutionTrackerBase.h"
#include "adapter/common/feed/PrivateFeedCallbacks.h"
#include "adapter/common/rest/RestFetch.h"
#include "connect/https/message/HttpsRequest.h"
#include "connect/https/message/HttpsResponse.h"
#include "connect/https/message/HttpsResult.h"
#include "engine/execution/ExecutionEngine.h"
#include "io/IOContext.h"
#include "io/Timer.h"
#include "model/account/AccountBalance.h"
#include "model/funding/FundingPayment.h"
#include "live/execution/ExecutionClientStats.h"
#include "live/execution/LookUp.h"
#include "live/execution/OrderRequest.h"
#include "live/execution/OrderRequestFailure.h"
#include "live/execution/RequestAnswer.h"

namespace scoof::live {
    // What every venue's execution client shares: it sends orders by the venue's REST API, and
    // passes the engine what becomes of them from the venue's private feed, whose tracker it
    // tracks them in. The venue's client builds and signs the requests, and reads the answers.
    //
    // - An order is tracked before it is sent, so that its pushes are known for its own. The
    //   answer to placing it accepts it, or rejects it saying why; the pushes then fill, amend
    //   and cancel it. An answer and a push that say the same are passed on once.
    // - An order the venue could not take as it is is rejected without being sent.
    // - A modify or cancel the venue refuses leaves the order as it was, which
    //   on_request_failed tells. So does a request whose answer was lost: a POST is never sent
    //   twice, as the venue may have placed the order.
    // - A submit whose outcome is unknown is followed up, for a venue whose client can look an
    //   order up: unless a push has told what became of the order by each of `look_up_delays`
    //   after the answer, the venue is asked. An order it has is moved on as it says; one it has
    //   not had after the last look-up is rejected, as never placed. Without look-ups, or while
    //   they fail, the order stays submitted until the pushes tell.
    //
    // Not thread-safe: use it on the loop's thread, as the engine is.
    class RestExecutionClient: public ExecutionClient {
    public:
        // Forgets the orders that are closed, and the counters; the venue keeps the open orders.
        void reset() override;

        // Whether it can trade: its private feed logged in, and whatever else the venue needs,
        // such as the account synced. What a LiveNode waits for.
        [[nodiscard]]
        virtual bool ready() const noexcept = 0;

        // Forgets the orders that are closed, which are kept to tell repeated pushes; how many.
        // For a client that runs long, now and then.
        std::size_t forget_closed();

        [[nodiscard]]
        const ExecutionClientStats& stats() const noexcept {
            return _stats;
        }

    protected:
        // What the client tells besides the engine: of each event and position after it, and of
        // the requests that failed.
        struct Listeners final {
            std::function<void(const OrderEvent& event)> on_order_event{};
            std::function<void(const PositionSnapshot& snapshot)> on_position{};
            std::function<void(const FundingPayment& payment)> on_funding{};
            std::function<void(const OrderRequestFailure& failure)> on_request_failed{};
        };

        using LookUpDone = std::move_only_function<void(LookUp outcome, std::string reason)>;

        // `venue` is its id and venue; `clock` stamps what it makes, the system clock if empty.
        // `context` runs the follow-ups' timers, and must outlive it.
        RestExecutionClient(std::string_view venue, const io::IOContext& context, adapter::RestSend send, adapter::Clock clock, Listeners listeners,
                            std::vector<std::chrono::milliseconds> look_up_delays);
        ~RestExecutionClient() override = default;

        // The venue's private feed's tracker, which the orders are tracked in.
        [[nodiscard]]
        virtual adapter::ExecutionTrackerBase& tracker() noexcept = 0;

        // What the venue's answer to `request` says.
        [[nodiscard]]
        virtual RequestAnswer read_answer(const https::HttpsResponse& response, OrderRequest request) = 0;

        // Asks the venue about `order`, applying what it says to the tracker and passing the
        // events on, then calls `done`; never from inside this call. By default, it cannot.
        virtual void look_up(const Order& order, LookUpDone done);

        // The venue's private feed's callbacks, those of `user` with the orders' events and
        // positions passed to the engine first, and the account's balances to the engine.
        template<typename Balances>
        [[nodiscard]]
        adapter::PrivateFeedCallbacks<Balances> feed_callbacks(adapter::PrivateFeedCallbacks<Balances> user) {
            user.on_order_event = [this](const OrderEvent& event) { deliver(event); };
            user.on_position = [this](const PositionSnapshot& snapshot) { deliver(snapshot); };
            user.on_funding = [this](const FundingPayment& payment) { deliver(payment); };
            user.on_account_balances = [this](const std::span<const AccountBalance> balances) { deliver(balances); };
            return user;
        }

        // Tracks `order` and sends `request`, which places it; or rejects it, unsent, if an
        // order of its client id is tracked already.
        void send_submit(const Order& order, https::HttpsRequest request);
        // Sends `request`, which modifies or cancels the order `id`.
        void send(https::HttpsRequest request, const ClientOrderId& id, OrderRequest kind);
        // Sends `request`, a query, and gives `done` the result, unless the client is gone.
        void fetch(https::HttpsRequest request, std::move_only_function<void(const https::HttpsResult& result)> done);

        // Rejects `id`'s order, which the venue could not take as it is, without sending it.
        void reject_unsent(const ClientOrderId& id, std::string reason);
        // Tells that a modify or cancel of `id`'s order was not sent, and why.
        void refuse_unsent(const ClientOrderId& id, OrderRequest kind, std::string reason);

        // Passes `event`, which the tracker took, `snapshot` or `payment` on to the engine and
        // the listeners.
        void deliver(const OrderEvent& event);
        void deliver(const std::vector<OrderEvent>& events);
        void deliver(const PositionSnapshot& snapshot);
        void deliver(const FundingPayment& payment);
        // Passes the account's `balances` on to the engine.
        void deliver(std::span<const AccountBalance> balances);

        // Counts a poll of the funding of a venue that pushes none, as it went.
        void count_funding_poll(const bool succeeded) noexcept {
            ++(succeeded ? _stats.funding_polls : _stats.funding_poll_failures);
        }

        [[nodiscard]]
        const io::IOContext& loop() const noexcept {
            return _context;
        }

        [[nodiscard]]
        std::chrono::milliseconds now() const;

    private:
        void on_answer(const ClientOrderId& id, OrderRequest kind, const https::HttpsResult& result);
        void reject(const ClientOrderId& id, std::string reason, bool tracked);
        void failed(const ClientOrderId& id, OrderRequest kind, std::string reason, bool outcome_unknown);
        // Applies `event`, of an answer, to the tracker, and passes it on unless a push did.
        void apply(const OrderEvent& event);
        // Looks up `id`'s order after the `attempt`th delay, unless a push tells first.
        void follow_up(const ClientOrderId& id, std::size_t attempt);
        void on_looked_up(const ClientOrderId& id, std::size_t attempt, LookUp outcome, std::string reason);

        const io::IOContext& _context;
        adapter::RestSend _send;
        adapter::Clock _clock;
        Listeners _listeners;
        std::vector<std::chrono::milliseconds> _look_up_delays;
        ExecutionClientStats _stats;
        std::unordered_map<ClientOrderId, io::Timer> _follow_ups;
        // Lets the answers to requests in flight find the client, unless it is gone.
        std::shared_ptr<RestExecutionClient*> _self;
    };
}
