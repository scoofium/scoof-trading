#pragma once

#include <optional>
#include <span>
#include <string_view>

#include "model/account/AccountBalance.h"
#include "model/order/ModifyOrder.h"
#include "model/order/Order.h"
#include "model/funding/FundingPayment.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/PositionSnapshot.h"
#include "tools/str/CString.h"

namespace scoof {
    class ExecutionEngine;

    // Adapter to one venue's trading: it sends the orders the engine routes to it, and feeds
    // back, with handle_event(), what the venue does with them, with handle_snapshot() the
    // positions the venue reports, and with handle_balances() the account's balances, of which
    // the engine makes those of pairs. Subclass it; the engine owns it from register_client().
    //
    // The handle_ functions are defined with the engine they call, in
    // engine/execution/ExecutionEngine.h, which a client that reports through them includes.
    class ExecutionClient {
    public:
        explicit ExecutionClient(const std::string_view id, const std::optional<std::string_view> venue = std::nullopt):
            _id(id),
            _venue(venue) {}

        virtual ~ExecutionClient() = default;

        ExecutionClient(const ExecutionClient&) = delete;
        ExecutionClient& operator=(const ExecutionClient&) = delete;

        [[nodiscard]]
        std::string_view id() const noexcept {
            return _id.view();
        }

        // The venue it is routed for by default, if any.
        [[nodiscard]]
        std::optional<std::string_view> venue() const noexcept {
            return _venue ? std::optional(_venue->view()) : std::nullopt;
        }

        virtual void start() = 0;
        virtual void stop() = 0;
        virtual void reset() = 0;

        // Sends `order`, submitted already, to the venue. Answer, now or later, with
        // handle_event(): OrderAccepted or OrderRejected, then its fills, and so on.
        virtual void submit(const Order& order) = 0;

        // Asks the venue for `command`'s terms for `order`, which is open; OrderUpdated answers.
        virtual void modify(const Order& order, const ModifyOrder& command) = 0;

        // Asks the venue to cancel `order`, which is open; OrderCanceled answers.
        virtual void cancel(const Order& order) = 0;

    protected:
        // Passes `event` of an order on to the engine; false if it refused it, or the client is
        // detached.
        bool handle_event(const OrderEvent& event);

        // Passes the venue's view of a position on to the engine.
        bool handle_snapshot(const PositionSnapshot& snapshot);

        // Passes funding the venue charged or paid a position on to the engine.
        bool handle_funding(const FundingPayment& payment);

        // Passes the account's balances, as the venue reports them, on to the engine, as those
        // of the venue it is routed for, or of any if it has none.
        bool handle_balances(std::span<const AccountBalance> balances);

    private:
        friend class ExecutionEngine;

        CString<> _id;
        std::optional<CString<>> _venue;
        ExecutionEngine* _engine = nullptr;
    };
}
