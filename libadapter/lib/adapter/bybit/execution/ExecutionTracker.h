#pragma once

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <vector>

#include "adapter/bybit/protocol/msg/Execution.h"
#include "adapter/bybit/protocol/msg/Order.h"
#include "adapter/bybit/protocol/msg/Position.h"
#include "adapter/bybit/protocol/msg/Wallet.h"
#include "adapter/common/execution/ExecutionTrackerBase.h"
#include "model/account/AccountBalance.h"
#include "model/domain/Currencies.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingPayment.h"
#include "model/instrument/Instruments.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/PositionSnapshot.h"

namespace scoof::adapter::bybit {
    // Keeps the model's orders and positions from Bybit's private topics: "order", which sends
    // each order whole as it changes, "execution", its trades and the funding its positions
    // paid or were paid, and "position". Each update
    // gives the events it moved its order through, for the owner to pass on. Runs on one
    // thread; not thread-safe.
    //
    // The two topics are separate streams, so their messages cross: an order closed while some
    // of its fills have not come is closed when they do, and fills of an order not yet seen
    // wait, a few hundred at most, for it. Positions are kept in one-way mode.
    class ExecutionTracker final: public ExecutionTrackerBase {
    public:
        // The most fills kept for orders not seen yet; older ones are dropped.
        static constexpr std::size_t MAX_WAITING_FILLS = 256;

        // The registries must outlive the tracker.
        ExecutionTracker(const Instruments& instruments, const Currencies& currencies);

        // The client id the tracker knows `order` by: its orderLinkId, or, for an order without
        // one, its orderId. None for an order with neither.
        [[nodiscard]]
        static std::optional<ClientOrderId> client_order_id(const scoof::bybit::Order& order);

        // The events `order` moved its order through, applied, in order; nothing for what is
        // not converted.
        std::vector<OrderEvent> on_order(const scoof::bybit::Order& order, LocalTime ts_local);

        // The fill `execution` is, and the close of its order that waited for it, if one did.
        std::vector<OrderEvent> on_execution(const scoof::bybit::Execution& execution, LocalTime ts_local);

        // Whether `execution` is funding, for on_funding(), rather than for on_execution().
        [[nodiscard]]
        static bool is_funding(const scoof::bybit::Execution& execution) noexcept;

        // The funding `execution` paid or charged a position, applied to the tracker's position;
        // nothing for one not converted, or of a position not kept here.
        [[nodiscard]]
        std::optional<FundingPayment> on_funding(const scoof::bybit::Execution& execution, LocalTime ts_local);

        // Bybit's view of a position; seeds the tracker's when it has none.
        [[nodiscard]]
        std::optional<PositionSnapshot> on_position(const scoof::bybit::Position& position, LocalTime ts_local);

        // The balances of `wallet`'s coins, of those the currencies know: its wallet balance,
        // and what of it is locked in spot orders.
        [[nodiscard]]
        std::vector<AccountBalance> on_wallet(const scoof::bybit::Wallet& wallet) const;

    private:
        // Applies the fills that waited for `tracked`'s order.
        void apply_waiting(Tracked& tracked, std::vector<OrderEvent>& applied);

        const Currencies& _currencies;
        std::deque<OrderFilled> _waiting; // fills of orders not seen yet, oldest first
    };
}
